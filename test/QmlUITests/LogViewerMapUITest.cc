#include "LogViewerMapUITest.h"

#include <cstring>

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtQml/QJSValue>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "DataFlashTestLog.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "QGCFileDialogController.h"
#include "QGroundControlQmlGlobal.h"
#include "SurfacePatchModel.h"

UT_REGISTER_TEST(LogViewerMapUITest, TestLabel::Integration)

// A climb to the north-east, far from any default map position
const QList<QGeoCoordinate> LogViewerMapUITest::_logPath = {
    QGeoCoordinate(64.1300, -21.9000, 50.0),
    QGeoCoordinate(64.1320, -21.8950, 80.0),
    QGeoCoordinate(64.1340, -21.8900, 120.0),
    QGeoCoordinate(64.1360, -21.8850, 150.0),
};

void LogViewerMapUITest::init()
{
    // The log of these tests is an ArduPilot one, which the Log Viewer only opens with ArduPilot support
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    QmlUITestBase::init();
}

QGeoCoordinate LogViewerMapUITest::_logPathCenter()
{
    return QGeoCoordinate((_logPath.first().latitude() + _logPath.last().latitude()) / 2.0, (_logPath.first().longitude() + _logPath.last().longitude()) / 2.0);
}

GeoMapCamera* LogViewerMapUITest::_mapCamera(QQuickItem* map)
{
    return map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
}

QVariantList LogViewerMapUITest::_drawnCoordinates(QQuickItem* pathRibbon)
{
    QVariant coordinates = pathRibbon->property("coordinates");
    if (coordinates.metaType() == QMetaType::fromType<QJSValue>()) {
        coordinates = coordinates.value<QJSValue>().toVariant();
    }
    return coordinates.toList();
}

bool LogViewerMapUITest::_writeGpsBinLog(const QString& filePath, const QList<QGeoCoordinate>& logPath, bool takesOff)
{
    QByteArray bytes;
    DataFlashTestLog::appendGpsFormat(bytes);
    for (qsizetype i = 0; i < logPath.size(); i++) {
        DataFlashTestLog::appendGps(bytes, static_cast<uint64_t>(i + 1) * 1000000ULL, 0, 3 /* 3D fix */, logPath[i]);
    }

    if (takesOff) {
        // EV: Q(TimeUS) + B(Id) = 9 byte payload. Not Landed between the first two path points.
        constexpr uint8_t kEventType = 160;
        constexpr char kNotLandedEvent = 28;
        DataFlashTestLog::appendBinMessage(bytes, DataFlashTestLog::kFmtType, DataFlashTestLog::makeFmtPayloadStr(kEventType, 12, "EV", "QB", "TimeUS,Id"));
        QByteArray payload(9, '\0');
        const uint64_t timeUs = 1500000ULL;
        memcpy(payload.data(), &timeUs, 8);
        payload[8] = kNotLandedEvent;
        DataFlashTestLog::appendBinMessage(bytes, kEventType, payload);
    }

    QFile file(filePath);
    return file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size());
}

QQuickItem* LogViewerMapUITest::_openLogOnMapTab(bool takesOff, const QList<QGeoCoordinate>& logPath)
{
    const auto fail = [](const char* message) -> QQuickItem* {
        QTest::qFail(message, __FILE__, __LINE__);
        return nullptr;
    };

    if (!_logDir.isValid()) {
        return fail("No temporary directory for the log");
    }
    const QString logFile = QDir(_logDir.path()).filePath(QStringLiteral("flight.bin"));
    if (!_writeGpsBinLog(logFile, logPath, takesOff)) {
        return fail("Could not write the log");
    }

    startUI();
    if (QTest::currentTestFailed()) {
        return nullptr;
    }
    if (QGroundControlQmlGlobal::flightMapPosition().distanceTo(_logPathCenter()) < 100000.0) {
        return fail("The shared map view is at the log path: the test cannot tell them apart");
    }

    if (!clickToolSelectDropdownButton(QStringLiteral("toolbar_viewAnalyze")) || !clickButton(QStringLiteral("analyzeButton_Log Viewer"))) {
        return fail("Log Viewer page not opened");
    }
    QGCFileDialogController::setTestNextFileForAccept(logFile);
    if (!clickButton(QStringLiteral("logViewer_openBinButton")) || !clickButton(QStringLiteral("logViewer_mapTabButton"))) {
        return fail("Log not opened on the Map tab");
    }
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("logViewer_map"), TestTimeout::mediumMs());
    if (!map) {
        return fail("Log Viewer map not shown");
    }
    return map;
}

void LogViewerMapUITest::_pathFittedAndViewKeptAcrossTabs()
{
    QQuickItem* const map = _openLogOnMapTab();
    if (!map) {
        return;
    }
    GeoMapCamera* const camera = _mapCamera(map);
    QVERIFY2(camera, "GeoMapCamera not found");

    // The log was parsed while the map had no size: the fit happens when the tab is shown
    QTRY_VERIFY2_WITH_TIMEOUT(
        camera->center().distanceTo(_logPathCenter()) < 50.0,
        qPrintable(QStringLiteral("map is at %1, not on the log path at %2").arg(camera->center().toString(), _logPathCenter().toString())), TestTimeout::mediumMs());
    const QGeoCoordinate sharedPosition = QGroundControlQmlGlobal::flightMapPosition();

    // The view the user moved to is still there after a visit to another tab: neither fitted to the path again
    // nor replaced by the shared view
    const QGeoCoordinate moved = _logPathCenter().atDistanceAndAzimuth(3000.0, 90.0);
    camera->setCenter(moved);
    QVERIFY(clickButton(QStringLiteral("logViewer_chartingTabButton")));
    QTRY_VERIFY_WITH_TIMEOUT(!map->isVisible(), TestTimeout::shortMs());
    QVERIFY(clickButton(QStringLiteral("logViewer_mapTabButton")));
    QTRY_VERIFY_WITH_TIMEOUT(map->isVisible(), TestTimeout::shortMs());
    QCoreApplication::processEvents();
    QVERIFY2(camera->center().distanceTo(moved) < 1.0, qPrintable(QStringLiteral("map moved to %1 when its tab was shown again").arg(camera->center().toString())));

    QVERIFY2(QGroundControlQmlGlobal::flightMapPosition().distanceTo(sharedPosition) < 1.0, "the Log Viewer map saved its position to the shared view");

    stopUI();
}

void LogViewerMapUITest::_pathDrawnAtAltitudeIn3D()
{
    QQuickItem* const map = _openLogOnMapTab();
    if (!map) {
        return;
    }
    GeoMapCamera* const camera = _mapCamera(map);
    QVERIFY2(camera, "GeoMapCamera not found");
    QQuickItem* const path = findItem(map, QStringLiteral("logViewerMap_path"));
    QVERIFY2(path, "path ribbon not found");

    QTRY_COMPARE_WITH_TIMEOUT(_drawnCoordinates(path).size(), _logPath.size(), TestTimeout::mediumMs());
    const QVariantList coordinates = _drawnCoordinates(path);
    for (qsizetype i = 0; i < _logPath.size(); i++) {
        const QGeoCoordinate coordinate = coordinates[i].value<QGeoCoordinate>();
        QVERIFY(coordinate.distanceTo(_logPath[i]) < 1.0);
        QCOMPARE(coordinate.altitude(), _logPath[i].altitude());
    }

    // The mode button of this map, not the one of the Fly View map under the Analyze view
    QQuickItem* const modeButton = findItem(map, QStringLiteral("geoMapModeButton"));
    QVERIFY2(modeButton && modeButton->isVisible(), "no 2D/3D button on the Log Viewer map");
    QCOMPARE(camera->mode(), GeoMapCamera::Mode::Mode2D);
    QVERIFY(_clickItemAt(modeButton, 0.5, 0.5, modeButton->objectName()));
    QTRY_COMPARE_WITH_TIMEOUT(camera->mode(), GeoMapCamera::Mode::Mode3D, TestTimeout::shortMs());

    stopUI();
}

void LogViewerMapUITest::_pathRaisedToTerrainOnlyAtLoggedGroundPoint_data()
{
    QTest::addColumn<bool>("takesOff");

    // A log which starts in the air, or does not say, is drawn at its logged altitude
    QTest::newRow("no ground state in the log") << false;
    QTest::newRow("first point on the ground") << true;
}

void LogViewerMapUITest::_pathRaisedToTerrainOnlyAtLoggedGroundPoint()
{
    QFETCH(bool, takesOff);

    QQuickItem* const map = _openLogOnMapTab(takesOff);
    if (!map) {
        return;
    }
    QQuickItem* const path = findItem(map, QStringLiteral("logViewerMap_path"));
    QVERIFY2(path, "path ribbon not found");
    auto* const surfaceModel = map->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
    QVERIFY2(surfaceModel, "SurfacePatchModel not found");
    QTRY_COMPARE_WITH_TIMEOUT(_drawnCoordinates(path).size(), _logPath.size(), TestTimeout::mediumMs());

    const auto altitudeBias = [path] { return path->property("altitudeBias").toDouble(); };
    if (takesOff) {
        const QGeoCoordinate groundPoint = _logPath.first();
        QTRY_VERIFY2_WITH_TIMEOUT(qAbs(altitudeBias() - (surfaceModel->terrainDataHeightAt(groundPoint) - groundPoint.altitude())) < 0.01,
                                  qPrintable(QStringLiteral("path raised by %1 with the terrain at %2").arg(altitudeBias()).arg(surfaceModel->terrainDataHeightAt(groundPoint))),
                                  TestTimeout::mediumMs());
        QVERIFY(!qFuzzyIsNull(altitudeBias()));
    } else {
        QCOMPARE(altitudeBias(), 0.0);
    }

    stopUI();
}

void LogViewerMapUITest::_tallPathFittedInViewOnce_data()
{
    QTest::addColumn<bool>("takesOff");
    QTest::addColumn<double>("startAltitude");
    QTest::addColumn<double>("topAltitude");

    // Nothing to fit on the ground under either path. The height of the first is over its ground point, the
    // height of the second over the terrain: its own lowest point is as high as its top.
    QTest::newRow("climb from a ground point") << true << 50.0 << 250.0;
    QTest::newRow("hover without a ground point") << false << 5000.0 << 5001.0;
}

void LogViewerMapUITest::_tallPathFittedInViewOnce()
{
    QFETCH(bool, takesOff);
    QFETCH(double, startAltitude);
    QFETCH(double, topAltitude);

    const QGeoCoordinate start = _logPath.first();
    const QList<QGeoCoordinate> tallPath = {
        QGeoCoordinate(start.latitude(), start.longitude(), startAltitude),
        QGeoCoordinate(start.latitude() + 0.00001, start.longitude(), (startAltitude + topAltitude) / 2.0),
        QGeoCoordinate(start.latitude(), start.longitude(), topAltitude),
    };

    QQuickItem* const map = _openLogOnMapTab(takesOff, tallPath);
    if (!map) {
        return;
    }
    GeoMapCamera* const camera = _mapCamera(map);
    QVERIFY2(camera, "GeoMapCamera not found");
    GeoScene* const scene = map->findChild<GeoScene*>(QStringLiteral("geoMapScene"));
    QVERIFY2(scene, "GeoScene not found");
    QQuickItem* const path = findItem(map, QStringLiteral("logViewerMap_path"));
    QVERIFY2(path, "path ribbon not found");

    // The top of the path as it is drawn is inside the map, once the switch to 3D has settled
    const auto topOfPathInView = [&] {
        if ((camera->mode() != GeoMapCamera::Mode::Mode3D) || !qFuzzyCompare(camera->tilt(), camera->default3DTilt()) || !qFuzzyCompare(scene->terrainScale(), 1.0)) {
            return false;
        }
        const QGeoCoordinate top(tallPath.last().latitude(), tallPath.last().longitude(), topAltitude + path->property("altitudeBias").toDouble());
        const QVariant screenPosition = scene->screenPositionFor(top);
        return screenPosition.isValid() && QRectF(0, 0, map->width(), map->height()).contains(screenPosition.toPointF());
    };
    const auto viewMessage = [&] { return QStringLiteral("top of the path not in view: camera %1 m away at tilt %2").arg(camera->distance()).arg(camera->tilt()); };

    // Fitted to the path, from where its top is in view in 3D
    QTRY_VERIFY_WITH_TIMEOUT(camera->center().distanceTo(start) < 50.0, TestTimeout::mediumMs());
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QTRY_VERIFY2_WITH_TIMEOUT(topOfPathInView(), qPrintable(viewMessage()), TestTimeout::mediumMs());

    // A view the user moves to is theirs, also one from too close to see the top of the path: a switch to 3D
    // leaves it alone
    for (const double userDistance : {camera->distance() * 4.0, GeoMapCamera::kMinDistance}) {
        camera->setMode(GeoMapCamera::Mode::Mode2D);
        camera->setDistance(userDistance);
        camera->setMode(GeoMapCamera::Mode::Mode3D);
        QTRY_VERIFY_WITH_TIMEOUT(qFuzzyCompare(scene->terrainScale(), 1.0), TestTimeout::mediumMs());
        QCOMPARE(camera->distance(), userDistance);
    }

    stopUI();
}

void LogViewerMapUITest::_smallPathFittedNoNearerThanMapDetail_data()
{
    QTest::addColumn<double>("climb");

    // Neither path has ground under it to fit, nor a height which keeps the camera away (issue #15439)
    QTest::newRow("stationary on the ground") << 0.0;
    QTest::newRow("low hover") << 2.0;
}

void LogViewerMapUITest::_smallPathFittedNoNearerThanMapDetail()
{
    QFETCH(double, climb);

    const QGeoCoordinate start = _logPath.first();
    const QList<QGeoCoordinate> smallPath = {
        start,
        QGeoCoordinate(start.latitude() + 0.000001, start.longitude(), start.altitude() + climb),
        QGeoCoordinate(start.latitude(), start.longitude(), start.altitude()),
    };

    QQuickItem* const map = _openLogOnMapTab(true /* takesOff */, smallPath);
    if (!map) {
        return;
    }
    GeoMapCamera* const camera = _mapCamera(map);
    QVERIFY2(camera, "GeoMapCamera not found");

    QTRY_VERIFY_WITH_TIMEOUT(camera->center().distanceTo(start) < 50.0, TestTimeout::mediumMs());

    // Same value as _maxFitZoomLevel of LogViewerMap.qml, repeated here so that a change to it is a deliberate
    // one: the fit stops at this zoom level rather than at the nearest the camera goes
    constexpr double kMaxFitZoomLevel = 19.0;
    const double zoomLevel = camera->zoomLevelForDistance(camera->distance());
    QVERIFY2(qAbs(zoomLevel - kMaxFitZoomLevel) < 0.01, qPrintable(QStringLiteral("fitted at zoom level %1 from %2 m away").arg(zoomLevel).arg(camera->distance())));

    stopUI();
}
