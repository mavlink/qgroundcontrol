#include "FlyViewGeoUITest.h"

#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QLineF>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtCore/QRegularExpression>
#include <QtCore/QtMath>
#include <QtCore/QtNumeric>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPointingDevice>
#include <QtGui/QPolygonF>
#include <QtGui/QQuaternion>
#include <QtGui/QVector3D>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoPositionInfo>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "BuildingGeometry.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "FlightMapViewFixture.h"
#include "FlyViewSettings.h"
#include "GPSManager.h"
#include "GPSProtocolMath.h"
#include "GPSSourceHealth.h"
#include "GeoMapCamera.h"
#include "GeoMapItem.h"
#include "GeoMapProjectedPath.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "GimbalControllerSettings.h"
#include "MAVLinkProtocol.h"
#include "MapPositionTracker.h"
#include "MissionController.h"
#include "MissionManager.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PlanMasterController.h"
#include "PlanPanelUITestBase.h"
#include "PositionManager.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCMapCircle.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "Support/GPSTestHelpers.h"
#include "SurfacePatchModel.h"
#include "TerrainTest.h"
#include "TileMath.h"
#include "Vehicle.h"
#include "VideoSettings.h"
#include "VisualMissionItem.h"

UT_REGISTER_TEST(FlyViewGeoUITest)

namespace {

const QGeoCoordinate kMapCenter(47.6329078, -122.0876875);
// Integer window coordinates round each end of a drag by up to half a pixel
constexpr qreal kPixelTolerance = 1.5;

// Screen position of a circle's radius handle, which is drawn due east of the center
std::optional<QPointF> radiusHandleScreenPos(const GeoMapCamera* cam, const QGeoCoordinate& center, double radius, double handleZ)
{
    return cam->worldToScreen(TileMath::geoToWorld(center.atDistanceAndAzimuth(radius, 90)), handleZ);
}

// Worst radius error from drag rounding: the ground spread of the handle position
// shifted by kPixelTolerance on both screen axes (a tilted camera skews the pixels)
std::optional<double> radiusToleranceMeters(const GeoMapCamera* cam, const QGeoCoordinate& center, double radius, double handleZ)
{
    const auto pos = radiusHandleScreenPos(cam, center, radius, handleZ);
    if (!pos) {
        return std::nullopt;
    }
    double tolerance = 0.0;
    for (const QPointF& corner : {QPointF(-1, -1), QPointF(-1, 1), QPointF(1, -1), QPointF(1, 1)}) {
        const QGeoCoordinate coord = cam->coordinateAtScreenPoint(*pos + (corner * kPixelTolerance), handleZ);
        if (!coord.isValid()) {
            return std::nullopt;
        }
        tolerance = qMax(tolerance, qAbs(center.distanceTo(coord) - radius));
    }
    return tolerance;
}

// A real window merges touch moves until the next frame's sync; render two
// frames per move so a sync is sure to follow the commit
void commitTouchMove(QQuickWindow* window, QTest::QTouchEventSequence& touch)
{
    touch.commit();
    for (int frame = 0; frame < 2; frame++) {
        QSignalSpy frameSpy(window, &QQuickWindow::frameSwapped);
        window->update();
        QVERIFY_SIGNAL_WAIT(frameSpy, TestTimeout::shortMs());
    }
}

}  // namespace

void FlyViewGeoUITest::_testStationaryGcsMarker()
{
    QVERIFY_NO_FAILURE(startUI());
    QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    QVERIFY(viewport);
    auto* const marker = viewport->parentItem()->findChild<QQuickItem*>(QStringLiteral("geoMapGcsIndicator"));
    QVERIFY(marker);

    auto* const manager = GPSManager::instance()->positionManager();
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*manager, source);
    auto* const health = manager->findChild<GPSSourceHealth*>(Qt::FindDirectChildrenOnly);
    QVERIFY(health);
    health->setFreshnessTimeout(std::chrono::milliseconds(500));
    const auto restoreFreshness = qScopeGuard([health] { health->setFreshnessTimeout(GPSSourceHealth::FRESHNESS_TIMEOUT); });
    QGeoPositionInfo fix(kMapCenter, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 3);
    source.publish(fix);
    QVERIFY(marker->isVisible());
    QCOMPARE(marker->property("coordinate").value<QGeoCoordinate>(), kMapCenter);
    const qreal liveOpacity = marker->opacity();

    QTRY_COMPARE_WITH_TIMEOUT(manager->sourceStatus(), PositionManager::SourceStatus::Stale, TestTimeout::longMs());
    QVERIFY(!manager->gcsPosition().isValid());
    QVERIFY(marker->isVisible());
    QCOMPARE(marker->property("coordinate").value<QGeoCoordinate>(), kMapCenter);
    QVERIFY(marker->opacity() > 0 && marker->opacity() < liveOpacity);
    // The map controls can still center on it.
    QCOMPARE(viewport->parentItem()->property("gcsPosition").value<QGeoCoordinate>(), kMapCenter);

    source.publish(fix);
    QCOMPARE(marker->opacity(), liveOpacity);
    source.fail(QGeoPositionInfoSource::AccessError);
    QVERIFY(!marker->isVisible());
}

void FlyViewGeoUITest::_testEngineEnabledAtStartup()
{
    Fact* const debugUIFact = SettingsManager::instance()->flyViewSettings()->geoMapDebugUI();
    debugUIFact->setRawValue(false);

    // Seed a non-default saved map view (QGroundControlQmlGlobal settings). The
    // adapter writes these same values, so expectations are constants, not read-backs.
    const QGeoCoordinate savedCenter(-33.8568, 151.2153);
    constexpr double kSavedZoom = 12.0;
    const auto savedViewGuard = TestFixtures::saveFlightMapView(savedCenter, kSavedZoom);

    QVERIFY_NO_FAILURE(startUI());

    // GeoMap is the Fly View map
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs()), "GeoMap adapter not visible");

    // The 3D viewport instantiates and the patch repeater populates from the
    // SurfaceModel regardless of render backend
    QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    QVERIFY2(viewport, "GeoMap 3D viewport not visible");
    QTRY_VERIFY_WITH_TIMEOUT(!viewport->findChildren<QObject*>(QStringLiteral("geoMapPatchDelegate")).isEmpty(), TestTimeout::mediumMs());

    // Debug chrome stays hidden until the setting is enabled (not reboot-required)
    QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("flyViewMapDebugOverlay"), 0), "Debug overlay visible although the debug UI setting is off");
    debugUIFact->setRawValue(true);
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("flyViewMapDebugOverlay")), "Debug overlay not visible");

    // Tile imagery flows end-to-end: the model is wired to the flight map
    // provider setting and every patch receives an image (the test tile
    // generator serves placeholders on cache miss, so no network is involved)
    auto* const patchModel = viewport->parentItem()->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
    QVERIFY2(patchModel, "SurfacePatchModel not found");
    QVERIFY2(!patchModel->mapType().isEmpty(), "Patch model not wired to a map provider");
    const auto allPatchesImaged = [patchModel] {
        if (patchModel->rowCount() == 0) {
            return false;
        }
        for (int row = 0; row < patchModel->rowCount(); row++) {
            if (!patchModel->data(patchModel->index(row), SurfacePatchModel::HasTileImageRole).toBool()) {
                return false;
            }
        }
        return true;
    };
    QTRY_VERIFY_WITH_TIMEOUT(allPatchesImaged(), TestTimeout::mediumMs());

    auto* const cam = viewport->parentItem()->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(cam, "GeoMapCamera not found");

    // Startup pose restored from the seeded saved view
    QCOMPARE_LT(cam->center().distanceTo(savedCenter), 1.0);
    const qreal savedZoomDistance = cam->distanceForZoomLevel(kSavedZoom);
    QCOMPARE_LT(qAbs(cam->distance() - savedZoomDistance), savedZoomDistance * 1e-6);

    // Scene camera node tracks the GeoMapCamera startup pose (overhead at the
    // saved map zoom distance, identity rotation, origin anchored at the camera center)
    QObject* const sceneCamera = viewport->findChild<QObject*>(QStringLiteral("geoMapSceneCamera"));
    QVERIFY2(sceneCamera, "Scene camera node not found");
    const QVector3D camPos = sceneCamera->property("position").value<QVector3D>();
    QCOMPARE_LT(qAbs(camPos.x()), 1.0f);
    QCOMPARE_LT(qAbs(camPos.y()), 1.0f);
    // Relative slack: float scene coordinates at a whole-earth distance
    QCOMPARE_LT(qAbs(camPos.z() - cam->distance()), 1.0 + (cam->distance() * 1e-6));
    const QQuaternion camRot = sceneCamera->property("rotation").value<QQuaternion>();
    QVERIFY(qFuzzyCompare(camRot, QQuaternion()));

    stopUI();
}

void FlyViewGeoUITest::_testCameraViewRestoredAtStartup_data()
{
    QTest::addColumn<GeoMapCamera::Mode>("savedMode");
    QTest::addColumn<double>("expectedTilt");
    QTest::addColumn<double>("expectedTerrainScale");

    // A tilt other than the mode's default, which the mode transition animation would replace
    QTest::addRow("3D keeps the saved tilt") << GeoMapCamera::Mode::Mode3D << 30.0 << 1.0;
    QTest::addRow("2D stays top-down") << GeoMapCamera::Mode::Mode2D << 0.0 << 0.0;
}

void FlyViewGeoUITest::_testCameraViewRestoredAtStartup()
{
    QFETCH(GeoMapCamera::Mode, savedMode);
    QFETCH(double, expectedTilt);
    QFETCH(double, expectedTerrainScale);

    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();

    constexpr double kSavedHeading = 120.0;
    flyViewSettings->geoMapCameraMode()->setRawValue(static_cast<int>(savedMode));
    setSavedSharedMapHeading(kSavedHeading);
    flyViewSettings->geoMapCameraTilt()->setRawValue(30.0);

    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, sceneRoot, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    // A mode transition left running would land on the mode's default tilt here
    QVERIFY(QMetaObject::invokeMethod(sceneRoot, "completeCameraAnimations"));
    QCOMPARE(cam->mode(), savedMode);
    QCOMPARE(cam->heading(), kSavedHeading);
    QCOMPARE(cam->tilt(), expectedTilt);
    QCOMPARE(sceneRoot->property("terrainScale").toDouble(), expectedTerrainScale);

    stopUI();
}

// Mode and tilt changes reach the settings once they settle, on entering the tile and when the UI closes, but not
// while in the tile, which forces its own 2D top-down view. The heading is shared with the other views as it changes,
// but not while in the tile either: the full view gets the shared heading back, as it does the shared zoom.
void FlyViewGeoUITest::_testCameraViewSavedOutsideTile()
{
    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    // A configured video stream is what makes the Fly View show tiles
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    QVERIFY_NO_FAILURE(startUI());

    QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
    QVERIFY2(adapter, "GeoMap adapter not visible");
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    Fact* const modeFact = flyViewSettings->geoMapCameraMode();
    Fact* const tiltFact = flyViewSettings->geoMapCameraTilt();
    constexpr int kMode3D = static_cast<int>(GeoMapCamera::Mode::Mode3D);
    constexpr double kFullViewHeading = 90.0;

    // Entering the tile saves the full view being left as it settles, not the mode transition under way
    cam->setMode(GeoMapCamera::Mode::Mode3D);
    cam->setHeading(kFullViewHeading);
    QVERIFY_NO_FAILURE(flyView().showVideo());
    QTRY_VERIFY_WITH_TIMEOUT(adapter->property("compact").toBool(), TestTimeout::mediumMs());
    QCOMPARE(modeFact->rawValue().toInt(), kMode3D);
    QCOMPARE(QGroundControlQmlGlobal::flightMapHeading(), kFullViewHeading);
    QCOMPARE(tiltFact->rawValue().toDouble(), GeoMapCamera::kDefault3DTilt);

    QSignalSpy modeSpy(modeFact, &Fact::rawValueChanged);
    QSignalSpy tiltSpy(tiltFact, &Fact::rawValueChanged);
    QCOMPARE(cam->mode(), GeoMapCamera::Mode::Mode2D);
    QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), 0.0, TestTimeout::mediumMs());
    constexpr double kTileHeading = 45.0;
    cam->setHeading(kTileHeading);

    // A save wrongly scheduled in the tile would fire one save delay after the last camera change
    const int saveDelayMs = adapter->property("cameraViewSaveDelayMs").toInt();
    QCOMPARE_GT(saveDelayMs, 0);
    QVERIFY_NO_SIGNAL_WAIT(modeSpy, saveDelayMs * 2);
    QCOMPARE(tiltSpy.count(), 0);
    QCOMPARE(QGroundControlQmlGlobal::flightMapHeading(), kFullViewHeading);

    // Back in the full view, the shared heading applies again instead of the one the tile was turned to, with the
    // restored mode
    QVERIFY_NO_FAILURE(flyView().showMap());
    QTRY_VERIFY_WITH_TIMEOUT(!adapter->property("compact").toBool(), TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(cam->heading(), kFullViewHeading, TestTimeout::mediumMs());
    QCOMPARE(QGroundControlQmlGlobal::flightMapHeading(), kFullViewHeading);
    QCOMPARE(modeFact->rawValue().toInt(), kMode3D);
    QCOMPARE(tiltFact->rawValue().toDouble(), GeoMapCamera::kDefault3DTilt);

    // A change still waiting to be saved is not lost when the UI closes
    QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), GeoMapCamera::kDefault3DTilt, TestTimeout::mediumMs());
    constexpr double kClosingTilt = 40.0;
    cam->setTilt(kClosingTilt);
    stopUI();
    QCOMPARE(tiltFact->rawValue().toDouble(), kClosingTilt);
}

// Quitting with the map in its tile keeps the saved full view, although the video going away during the close swaps the
// map back to the full view on the way out
void FlyViewGeoUITest::_testCloseInTileKeepsSavedCameraView()
{
    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    // A configured video stream is what makes the Fly View show tiles
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    QVERIFY_NO_FAILURE(startUI());

    QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
    QVERIFY2(adapter, "GeoMap adapter not visible");
    const auto [viewport, sceneRoot, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    Fact* const modeFact = flyViewSettings->geoMapCameraMode();
    Fact* const tiltFact = flyViewSettings->geoMapCameraTilt();
    constexpr double kFullViewHeading = 90.0;
    // Not the 3D default, which leaving the tile animates to
    constexpr double kFullViewTilt = 30.0;

    cam->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY(QMetaObject::invokeMethod(sceneRoot, "completeCameraAnimations"));
    cam->setTilt(kFullViewTilt);
    cam->setHeading(kFullViewHeading);
    QTRY_COMPARE_WITH_TIMEOUT(tiltFact->rawValue().toDouble(), kFullViewTilt, TestTimeout::mediumMs());

    QVERIFY_NO_FAILURE(flyView().showVideo());
    QTRY_VERIFY_WITH_TIMEOUT(adapter->property("compact").toBool(), TestTimeout::mediumMs());
    cam->setHeading(45);

    QVERIFY(QMetaObject::invokeMethod(_window, "finishCloseProcess"));
    // Stands in for a vehicle's video going away as the close disconnects it. The UI tests cannot play that:
    // VideoManager follows the active vehicle only once QGCApplication has initialized it.
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoDisabled));
    QTRY_VERIFY_WITH_TIMEOUT(!adapter->property("compact").toBool(), TestTimeout::mediumMs());
    stopUI();

    QCOMPARE(modeFact->rawValue().toInt(), static_cast<int>(GeoMapCamera::Mode::Mode3D));
    QCOMPARE(QGroundControlQmlGlobal::flightMapHeading(), kFullViewHeading);
    QCOMPARE(tiltFact->rawValue().toDouble(), kFullViewTilt);
}

// Exercises every camera gesture against the real view: left-drag pan,
// right-drag orbit, Shift+left-drag orbit (with pivot ring), Ctrl+left-drag
// first-person look, wheel zoom, and synthesized multi-touch (pinch zoom,
// two-finger twist).
void FlyViewGeoUITest::_testCameraGestures()
{
    QVERIFY_NO_FAILURE(startUI());

    QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    QVERIFY2(viewport, "GeoMap 3D viewport not visible");

    // Non-visual QObject sibling of the viewport: search from the scene root
    // item (the window-level QObject tree does not reach into the Loader item)
    auto* const cam = viewport->parentItem()->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(cam, "GeoMapCamera not found");

    const qreal w = viewport->width();
    const qreal h = viewport->height();
    QVERIFY2((w > 300) && (h > 300), "GeoMap viewport too small for gesture synthesis");

    // Gesture positions are viewport-local; QTest wants window coordinates
    const auto toWin = [viewport](qreal x, qreal y) { return viewport->mapToScene(QPointF(x, y)).toPoint(); };
    const QPoint center = toWin(w / 2, h / 2);

    // Unlock tilt gestures once up front: the mode change starts the animated
    // 2D->3D transition, so wait for it to settle before posing the camera
    cam->setMode(GeoMapCamera::Mode::Mode3D);
    QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), GeoMapCamera::kDefault3DTilt, TestTimeout::mediumMs());

    // Known pose before every gesture: mercator origin, heading 0, tilt 30,
    // distance 1500 (tilted so orbit/tilt deltas are observable both ways)
    const auto resetPose = [cam] { cam->lookAt(QGeoCoordinate(0, 0), 0, 30, 1500); };

    const auto mouseDrag = [this](Qt::MouseButton button, const QPoint& from, const QPoint& delta) { dragMouse(from, from + delta, button); };

    // Left drag: pan only — center moves, orientation and distance unchanged
    resetPose();
    const QGeoCoordinate centerBefore = cam->center();
    mouseDrag(Qt::LeftButton, center, QPoint(60, 40));
    QTRY_VERIFY_WITH_TIMEOUT(cam->center().distanceTo(centerBefore) > 1.0, TestTimeout::mediumMs());
    QCOMPARE(cam->heading(), 0.0);
    QCOMPARE(cam->tilt(), 30.0);
    QCOMPARE(cam->distance(), 1500.0);

    // Right drag right by a quarter of the width: orbit 90 deg heading
    resetPose();
    mouseDrag(Qt::RightButton, center, QPoint(qRound(w / 4), 0));
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(cam->heading() - 90.0) < 0.5, TestTimeout::mediumMs());
    QVERIFY(qAbs(cam->tilt() - 30.0) < 0.5);
    QCOMPARE(cam->distance(), 1500.0);

    // Right drag up a quarter of the height: tilt +45
    resetPose();
    mouseDrag(Qt::RightButton, center, QPoint(0, qRound(-h / 4)));
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(cam->tilt() - 75.0) < 0.5, TestTimeout::mediumMs());

    // Shift+left drag: same orbit — pivot ring visible at the press point
    // while dragging, pressed ground point pinned to its screen position,
    // ring gone on release
    resetPose();
    {
        const QPointF pressLocal(w / 2, h * 0.6);
        const QPoint pressPos = toWin(pressLocal.x(), pressLocal.y());
        const auto anchorBefore = cam->screenToGround(pressLocal);
        QVERIFY(anchorBefore.has_value());

        QTest::mousePress(_window, Qt::LeftButton, Qt::ShiftModifier, pressPos);
        const QPoint delta(qRound(w / 4), qRound(-h / 8));
        for (int i = 1; i <= 10; i++) {
            // QTest::mouseMove drops keyboard modifiers, which would deactivate
            // the modifier-gated handler: send the move with Shift held
            const QPoint pos = pressPos + ((delta * i) / 10);
            QMouseEvent move(QEvent::MouseMove, pos, _window->mapToGlobal(pos), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QGuiApplication::sendEvent(_window, &move);
        }

        QQuickItem* const pivotRing = findVisibleItem(_rootItem, QStringLiteral("geoMapOrbitPivotIndicator"));
        QVERIFY2(pivotRing, "Pivot ring not visible during Shift+left drag");
        const QPointF ringCenter = pivotRing->mapToScene(QPointF(pivotRing->width() / 2, pivotRing->height() / 2));
        QCOMPARE_LT((ringCenter - QPointF(pressPos)).manhattanLength(), 3.0);

        QTest::mouseRelease(_window, Qt::LeftButton, Qt::ShiftModifier, pressPos + delta);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(cam->heading() - 90.0) < 0.5, TestTimeout::mediumMs());
        QVERIFY(qAbs(cam->tilt() - 52.5) < 0.5);
        QCOMPARE(cam->distance(), 1500.0);

        // The clicked ground point never left its press screen position
        const auto anchorAfter = cam->screenToGround(pressLocal);
        QVERIFY(anchorAfter.has_value());
        QCOMPARE_LT((*anchorAfter - *anchorBefore).manhattanLength(), 2.0);

        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("geoMapOrbitPivotIndicator"), 0), "Pivot ring still visible after release");
    }

    // Ctrl+left drag: first-person look — the camera stays fixed while
    // heading/tilt follow the drag (center and distance re-solve). QTest
    // synthesizes Qt modifiers directly (no macOS native Ctrl-click
    // right-button swap), so this exercises lookHandler on every platform.
    resetPose();
    {
        const QPointF camGroundBefore = cam->cameraGroundPosition();
        const float camZBefore = cam->cameraPosition().z();

        QTest::mousePress(_window, Qt::LeftButton, Qt::ControlModifier, center);
        const QPoint delta(qRound(w / 4), qRound(h / 8));
        for (int i = 1; i <= 10; i++) {
            // QTest::mouseMove drops keyboard modifiers (see Shift+left drag above)
            const QPoint pos = center + ((delta * i) / 10);
            QMouseEvent move(QEvent::MouseMove, pos, _window->mapToGlobal(pos), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
            QGuiApplication::sendEvent(_window, &move);
        }

        // Look has no ground pivot: the orbit ring must not appear
        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("geoMapOrbitPivotIndicator"), 0), "Pivot ring visible during Ctrl+left look drag");

        QTest::mouseRelease(_window, Qt::LeftButton, Qt::ControlModifier, center + delta);

        // Quarter width = 90 deg heading; drag down an eighth = look down 22.5 deg
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(cam->heading() - 90.0) < 0.5, TestTimeout::mediumMs());
        QVERIFY(qAbs(cam->tilt() - 7.5) < 0.5);

        // Camera position unchanged; distance re-solved along the new view axis
        QCOMPARE_LT((cam->cameraGroundPosition() - camGroundBefore).manhattanLength(), 1.0);
        QCOMPARE_LT(qAbs(cam->cameraPosition().z() - camZBefore), 1.0f);
        const qreal expectedDistance = (1500.0 * std::cos(qDegreesToRadians(30.0))) / std::cos(qDegreesToRadians(7.5));
        QVERIFY(qAbs(cam->distance() - expectedDistance) < 1.0);
    }

    // Wheel up: zoom in; wheel down: zoom out
    resetPose();
    QTest::wheelEvent(_window, center, QPoint(0, 120));
    QTRY_VERIFY_WITH_TIMEOUT(cam->distance() < 1500.0, TestTimeout::mediumMs());
    resetPose();
    QTest::wheelEvent(_window, center, QPoint(0, -120));
    QTRY_VERIFY_WITH_TIMEOUT(cam->distance() > 1500.0, TestTimeout::mediumMs());

    QPointingDevice* const touchDevice = QTest::createTouchDevice();

    // Pinch spread: zoom in
    resetPose();
    {
        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchDevice);
        touch.press(0, center + QPoint(-50, 0)).press(1, center + QPoint(50, 0)).commit();
        for (int i = 1; i <= 10; i++) {
            QVERIFY_NO_FAILURE(commitTouchMove(_window, touch.move(0, center + QPoint(-50 - (i * 10), 0)).move(1, center + QPoint(50 + (i * 10), 0))));
        }
        touch.release(0, center + QPoint(-150, 0)).release(1, center + QPoint(150, 0)).commit();
    }
    QTRY_VERIFY_WITH_TIMEOUT(cam->distance() < 1500.0, TestTimeout::mediumMs());

    // Two-finger twist 90 deg visually counterclockwise (y-down screen): the
    // world follows the fingers, so heading decreases (mod 360). The
    // PinchHandler consumes the rotation applied before its activation
    // threshold, so assert a band rather than the exact angle.
    resetPose();
    {
        constexpr int r = 100;
        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchDevice);
        touch.press(0, center + QPoint(-r, 0)).press(1, center + QPoint(r, 0)).commit();
        for (int i = 1; i <= 18; i++) {
            const qreal a = -(i * 5) * M_PI / 180.0;  // decreasing angle = visual CCW with y down
            const QPoint d(qRound(r * qCos(a)), qRound(r * qSin(a)));
            QVERIFY_NO_FAILURE(commitTouchMove(_window, touch.move(0, center - d).move(1, center + d)));
        }
        touch.release(0, center + QPoint(0, r)).release(1, center + QPoint(0, -r)).commit();
    }
    QTRY_VERIFY_WITH_TIMEOUT(cam->heading() < 315.0, TestTimeout::mediumMs());
    QVERIFY2(cam->heading() > 265.0, qPrintable(QStringLiteral("twist overshot the finger rotation: %1").arg(cam->heading())));

    stopUI();
}

void FlyViewGeoUITest::_testGesturesOnItemsAboveMap_data()
{
    QTest::addColumn<QByteArray>("itemQml");
    QTest::addColumn<bool>("touch");

    // Scrolled to its top, so the downward drag below is one the list declines
    const QByteArray list = "import QtQuick; Flickable { contentHeight: height * 4; boundsBehavior: Flickable.StopAtBounds }";
    const QByteArray button = "import QtQuick.Controls; Button {}";
    // The virtual joystick pads are MultiPointTouchAreas (#15651)
    const QByteArray touchArea = "import QtQuick; MultiPointTouchArea {}";
    QTest::addRow("mouse drag past the end of a list") << list << false;
    QTest::addRow("touch drag past the end of a list") << list << true;
    QTest::addRow("mouse drag from a button") << button << false;
    QTest::addRow("touch drag from a button") << button << true;
    QTest::addRow("mouse drag on a touch area") << touchArea << false;
    QTest::addRow("touch drag on a touch area") << touchArea << true;
}

// A drag that starts on an item above the map belongs to that item, even when
// the item lets the drag go, so it must not pan the map. The same drag with the
// item hidden pans it.
void FlyViewGeoUITest::_testGesturesOnItemsAboveMap()
{
    QFETCH(QByteArray, itemQml);
    QFETCH(bool, touch);

    QVERIFY_NO_FAILURE(startUI());
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    QQmlComponent component(_engine);
    component.setData(itemQml, QUrl());
    std::unique_ptr<QQuickItem> item(qobject_cast<QQuickItem*>(component.create()));
    QVERIFY2(item, qPrintable(component.errorString()));
    item->setParentItem(_window->contentItem());
    item->setPosition(viewport->mapToScene(QPointF(viewport->width() / 4, viewport->height() / 4)));
    item->setSize(QSizeF(viewport->width() / 2, viewport->height() / 2));

    const QPoint from = item->mapToScene(QPointF(item->width() / 2, item->height() / 4)).toPoint();
    const QPoint to = from + QPoint(0, qRound(item->height() / 2));
    QPointingDevice* const touchDevice = QTest::createTouchDevice();
    const auto drag = [&] {
        if (!touch) {
            dragMouse(from, to);
            return;
        }
        QTest::QTouchEventSequence sequence = QTest::touchEvent(_window, touchDevice);
        sequence.press(0, from).commit();
        constexpr int steps = 10;
        for (int i = 1; i <= steps; i++) {
            QVERIFY_NO_FAILURE(commitTouchMove(_window, sequence.move(0, from + (((to - from) * i) / steps))));
        }
        sequence.release(0, to).commit();
    };

    cam->lookAt(QGeoCoordinate(0, 0), 0, 0, 1500);
    const QGeoCoordinate centerBefore = cam->center();
    QVERIFY_NO_FAILURE(drag());
    QCOMPARE(cam->center(), centerBefore);

    item->setVisible(false);
    QVERIFY_NO_FAILURE(drag());
    QTRY_VERIFY_WITH_TIMEOUT(cam->center().distanceTo(centerBefore) > 1.0, TestTimeout::mediumMs());

    stopUI();
}

void FlyViewGeoUITest::_testClickClosingDropPanelIsNotMapClick_data()
{
    QTest::addColumn<bool>("onButton");

    // #15740: the Fly View map click menu reopened at every click meant for a control
    QTest::addRow("click on the map") << false;
    QTest::addRow("click on a button above the map") << true;
}

// A click outside a DropPanel (the Fly View map click menu) only closes it. The next map click is a map click again.
void FlyViewGeoUITest::_testClickClosingDropPanelIsNotMapClick()
{
    QFETCH(bool, onButton);

    QVERIFY_NO_FAILURE(startUI());
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    QQmlComponent component(_engine);
    component.setData(
        "import QtQuick; import QtQuick.Controls; import QGroundControl.Controls; Item {"
        " property alias popup: popup; property alias button: button;"
        " Button { id: button; x: 200; width: 100; height: 40 }"
        " DropPanel { id: popup; dropViewPort: Qt.rect(0, 0, 150, 150);"
        "  sourceComponent: Component { Item { width: 50; height: 50 } } } }",
        QUrl());
    std::unique_ptr<QQuickItem> item(qobject_cast<QQuickItem*>(component.create()));
    QVERIFY2(item, qPrintable(component.errorString()));
    item->setParentItem(_window->contentItem());
    auto* const popup = item->property("popup").value<QObject*>();
    auto* const button = item->property("button").value<QQuickItem*>();
    QVERIFY(popup && button);

    const QPoint mapPoint = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() / 2)).toPoint();
    item->setPosition(viewport->mapToScene(QPointF(viewport->width() / 4, viewport->height() / 4)));
    button->setVisible(onButton);
    const QPoint clickPoint = onButton ? button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint() : mapPoint;

    QSignalSpy mapClickedSpy(geoMap, SIGNAL(mapClicked(QVariant)));
    QVERIFY(mapClickedSpy.isValid());

    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY_WITH_TIMEOUT(popup->property("opened").toBool(), TestTimeout::mediumMs());
    const QRectF panelRect(popup->property("x").toReal(), popup->property("y").toReal(), popup->property("width").toReal(), popup->property("height").toReal());
    QVERIFY(!item->mapRectToScene(panelRect).contains(clickPoint));
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, clickPoint);
    QTRY_VERIFY_WITH_TIMEOUT(!popup->property("visible").toBool(), TestTimeout::mediumMs());
    QCOMPARE(mapClickedSpy.count(), 0);

    button->setVisible(false);
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, mapPoint);
    QTRY_COMPARE_WITH_TIMEOUT(mapClickedSpy.count(), 1, TestTimeout::mediumMs());

    // Its palette binding needs the QGroundControl singleton, which stopUI() tears down
    item.reset();
    stopUI();
}

// The middle of the toolbar shows the map, so a drag there pans it. A drag on the panels beside it does not.
void FlyViewGeoUITest::_testMapPansThroughToolbarGap()
{
    QVERIFY_NO_FAILURE(startUI());
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    QQuickItem* const logo = findVisibleItem(_rootItem, QStringLiteral("toolbar_qgcLogo"));
    QQuickItem* const status = findVisibleItem(_rootItem, QStringLiteral("toolbar_mainStatusIndicator"));
    QQuickItem* const indicators = findVisibleItem(_rootItem, QStringLiteral("flyViewToolBarIndicators"));
    QVERIFY(logo && status && indicators);
    const qreal gapLeft = status->mapToScene(QPointF(status->width(), 0)).x();
    const qreal gapRight = indicators->mapToScene(QPointF(0, 0)).x();
    QVERIFY2(gapRight - gapLeft > 40, "No gap between the toolbar panels");

    const auto drag = [this](const QPointF& from) { dragMouse(from.toPoint(), from.toPoint() + QPoint(0, 150)); };

    cam->lookAt(QGeoCoordinate(0, 0), 0, 0, 1500);
    const QGeoCoordinate centerBefore = cam->center();
    QVERIFY_NO_FAILURE(drag(logo->mapToScene(QPointF(logo->width() / 2, logo->height() / 2))));
    QCOMPARE(cam->center(), centerBefore);

    QVERIFY_NO_FAILURE(drag(QPointF((gapLeft + gapRight) / 2, logo->height() / 2)));
    QTRY_VERIFY_WITH_TIMEOUT(cam->center().distanceTo(centerBefore) > 1.0, TestTimeout::mediumMs());

    stopUI();
}

// A toolbar wider than the window takes horizontal drags, so that the indicators past the edge can be reached
void FlyViewGeoUITest::_testNarrowToolbarScrolls()
{
    QVERIFY_NO_FAILURE(startUI());
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    QQuickItem* const logo = findVisibleItem(_rootItem, QStringLiteral("toolbar_qgcLogo"));
    QQuickItem* const status = findVisibleItem(_rootItem, QStringLiteral("toolbar_mainStatusIndicator"));
    QVERIFY(logo && status);

    // The panels right of the status text no longer fit
    const int width = qFloor(status->mapToScene(QPointF(status->width(), 0)).x());
    QVERIFY(setWindowWidth(width));

    const QGeoCoordinate centerBefore = cam->center();
    const qreal logoXBefore = logo->mapToScene(QPointF(0, 0)).x();
    const QPoint from(width / 2, qRound(logo->height() / 2));
    dragMouse(from, from - QPoint(width / 4, 0));
    QTRY_COMPARE_LT_WITH_TIMEOUT(logo->mapToScene(QPointF(0, 0)).x(), logoXBefore, TestTimeout::mediumMs());
    QCOMPARE(cam->center(), centerBefore);

    stopUI();
}

void FlyViewGeoUITest::_testVirtualJoystickKeepsThumb_data()
{
    QTest::addColumn<bool>("fingerOnMap");
    QTest::addRow("a thumb on each pad") << false;
    QTest::addRow("a thumb on a pad and a finger on the map") << true;
}

// Two fingers spreading apart pinch-zoom the map, but a thumb on a virtual joystick pad stays the stick's (#13450). A
// finger on the map lets the map's gestures take over every touch of the gesture, so a held stick turns the pinch off.
void FlyViewGeoUITest::_testVirtualJoystickKeepsThumb()
{
    QFETCH(bool, fingerOnMap);

    SettingsManager::instance()->appSettings()->virtualJoystick()->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this, fingerOnMap](QPointer<MockLink>, Vehicle*) {
                        const auto [viewport, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        // The first vehicle fix also changes zoom. Let it arrive before measuring the gesture.
                        QVERIFY(waitForMapVehiclePosition(geoMap));
                        QList<QQuickItem*> pads;
                        QVERIFY_TRUE_WAIT((pads = flyView().joystickPads()).size() == 2, TestTimeout::mediumMs());
                        const auto padCenter = [](const QQuickItem* pad) { return pad->mapToScene(QPointF(pad->width() / 2, pad->height() / 2)).toPoint(); };
                        QQuickItem* const pad = pads.at(0);
                        const QPoint thumb = padCenter(pad);
                        const QPoint finger = fingerOnMap ? viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() / 3)).toPoint() : padCenter(pads.at(1));
                        QVERIFY(QMetaObject::invokeMethod(geoMap, "completeCameraAnimations"));
                        const double distanceBefore = cam->distance();

                        QPointingDevice* const touchScreen = QTest::createTouchDevice();
                        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                        touch.press(0, thumb).commit();
                        touch.stationary(0).press(1, finger).commit();
                        QTRY_VERIFY(pad->property("touchActive").toBool());
                        const QPoint spread(40, 0);
                        constexpr int steps = 10;
                        for (int i = 1; i <= steps; i++) {
                            QVERIFY_NO_FAILURE(commitTouchMove(_window, touch.move(0, thumb - ((spread * i) / steps)).move(1, finger + ((spread * i) / steps))));
                        }
                        QVERIFY(pad->property("touchActive").toBool());
                        QCOMPARE_LT(pad->property("stickPositionX").toDouble(), pad->width() / 2);
                        QCOMPARE_LT(qAbs(cam->distance() - distanceBefore), 1.0);

                        touch.release(0, thumb - spread).release(1, finger + spread).commit();
                        QTRY_VERIFY(!pad->property("touchActive").toBool());
                    });
}

// 2D/3D mode switch: the mode flips immediately and locks tilt gestures in 2D;
// tilt and terrain displacement animate to the mode's target; the compass
// control animates heading back to north-up
void FlyViewGeoUITest::_testModeToggleAndCompass()
{
    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, sceneRoot, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    // Startup: 2D mode, flat terrain, toggle offers 3D
    QCOMPARE(cam->mode(), GeoMapCamera::Mode::Mode2D);
    QVERIFY(cam->isTopDown());
    QCOMPARE(sceneRoot->property("terrainScale").toDouble(), 0.0);
    QQuickItem* const modeButton = findVisibleItem(_rootItem, QStringLiteral("geoMapModeButton"));
    QVERIFY2(modeButton, "Mode toggle button not visible");
    QCOMPARE(modeButton->property("text").toString(), QStringLiteral("3D"));

    // Toggle to 3D: mode flips immediately, tilt and terrain animate up
    QVERIFY(clickButton(QStringLiteral("geoMapModeButton")));
    QCOMPARE(cam->mode(), GeoMapCamera::Mode::Mode3D);
    QCOMPARE(modeButton->property("text").toString(), QStringLiteral("2D"));
    QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), GeoMapCamera::kDefault3DTilt, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(sceneRoot->property("terrainScale").toDouble(), 1.0, TestTimeout::mediumMs());
    QVERIFY(!cam->isTopDown());

    // Toggle back to 2D: tilt and terrain animate down
    QVERIFY(clickButton(QStringLiteral("geoMapModeButton")));
    QCOMPARE(cam->mode(), GeoMapCamera::Mode::Mode2D);
    QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), 0.0, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(sceneRoot->property("terrainScale").toDouble(), 0.0, TestTimeout::mediumMs());
    QVERIFY(cam->isTopDown());

    // Tilt lock: a vertical right-drag in 2D must not pitch the map
    const QPoint center = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() / 2)).toPoint();
    QTest::mousePress(_window, Qt::RightButton, Qt::NoModifier, center);
    for (int i = 1; i <= 5; i++) {
        QTest::mouseMove(_window, center + QPoint(0, -i * 20));
    }
    QTest::mouseRelease(_window, Qt::RightButton, Qt::NoModifier, center + QPoint(0, -100));
    QCOMPARE(cam->tilt(), 0.0);

    // Compass reset from a heading past 180: wraps the short way back to north
    cam->setHeading(350);
    QVERIFY(clickButton(QStringLiteral("geoMapCompassButton")));
    QTRY_COMPARE_WITH_TIMEOUT(cam->heading(), 0.0, TestTimeout::mediumMs());

    stopUI();
}

// The debugHills dev override (settable from QML/C++ during development, no UI
// affordance) swaps the terrain height source for analytic sin-hills: toggling
// on delivers non-flat heights, toggling off flattens again. The test scene
// sits outside the synthetic terrain regions, so the terrain source itself
// delivers all-zero heights here (see TerrariumTileFetcherTest for real
// elevations).
void FlyViewGeoUITest::_testDebugHillsToggle()
{
    QVERIFY_NO_FAILURE(startUI());

    QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    QVERIFY2(viewport, "GeoMap 3D viewport not visible");

    auto* const patchModel = viewport->parentItem()->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
    QVERIFY2(patchModel, "SurfacePatchModel not found");

    const auto anyNonZeroHeight = [patchModel] {
        for (int row = 0; row < patchModel->rowCount(); row++) {
            const auto heights = patchModel->data(patchModel->index(row), SurfacePatchModel::HeightsRole).value<QList<float>>();
            for (float h : heights) {
                if (h > 0.0f) {
                    return true;
                }
            }
        }
        return false;
    };

    // Terrain is the default: flat zero heights outside the synthetic regions
    QVERIFY(!patchModel->debugHills());
    QVERIFY(patchModel->terrain());
    QTRY_COMPARE_WITH_TIMEOUT(patchModel->pendingCount(), 0, TestTimeout::mediumMs());
    QVERIFY(!anyNonZeroHeight());

    // Toggle hills on: non-flat heights
    patchModel->setDebugHills(true);
    QVERIFY(patchModel->debugHills());
    QTRY_VERIFY_WITH_TIMEOUT(anyNonZeroHeight(), TestTimeout::mediumMs());

    // Toggle back off: terrain source flattens again
    patchModel->setDebugHills(false);
    QVERIFY(!patchModel->debugHills());
    QTRY_COMPARE_WITH_TIMEOUT(patchModel->pendingCount(), 0, TestTimeout::mediumMs());
    QVERIFY(!anyNonZeroHeight());

    stopUI();
}

void FlyViewGeoUITest::_testBuildingsShownIn3D()
{
    const QString filePath = writeTempFile(QStringLiteral("buildings.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm")));
    SettingsManager::instance()->flyViewSettings()->osmFilePath()->setRawValue(filePath);
    QVERIFY_NO_FAILURE(startUI());
    const auto [viewport, sceneRoot, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    const auto buildingTiles = [map = sceneRoot] { return PlanPanelUI::findGeoMapItems(map, QStringLiteral("geoMapBuildingTile")); };
    QVERIFY(buildingTiles().isEmpty());

    cam->setMode(GeoMapCamera::Mode::Mode3D);
    QTRY_VERIFY_WITH_TIMEOUT(!buildingTiles().isEmpty(), TestTimeout::mediumMs());
    for (const QQuickItem* const item : buildingTiles()) {
        const auto* const tile = qobject_cast<const GeoMapItem*>(item);
        QVERIFY(tile);
        QVERIFY(tile->node3D());
        QVERIFY(tile->coordinate().distanceTo(QGeoCoordinate(47.398, 8.546)) < 1000);
        const auto* const geometry = tile->node3D()->findChild<BuildingGeometry*>();
        QVERIFY(geometry);
        QTRY_VERIFY_WITH_TIMEOUT(!geometry->vertexData().isEmpty(), TestTimeout::mediumMs());
    }

    cam->setMode(GeoMapCamera::Mode::Mode2D);
    QTRY_VERIFY_WITH_TIMEOUT(buildingTiles().isEmpty(), TestTimeout::mediumMs());

    stopUI();
}

void FlyViewGeoUITest::_testCircleEditHandles_data()
{
    QTest::addColumn<bool>("mode3D");
    QTest::addColumn<qreal>("heading");
    QTest::addColumn<qreal>("distance");
    QTest::addColumn<double>("altitude");  // NaN: ground-clamped circle

    QTest::addRow("2D ground-clamped") << false << 0.0 << 600.0 << qQNaN();
    QTest::addRow("3D ground-clamped") << true << 30.0 << 600.0 << qQNaN();
    QTest::addRow("3D absolute altitude") << true << 30.0 << 600.0 << 100.0;
}

// Orbit circle editing: a dragged handle stays under the cursor on the surface
// the circle is drawn on (terrain, or the horizontal plane at its altitude), at
// any camera tilt. The rotation arrows flip direction, and none of it pans the
// map or reaches the map-click popup. Handles hide when not interactive.
void FlyViewGeoUITest::_testCircleEditHandles()
{
    QFETCH(bool, mode3D);
    QFETCH(qreal, heading);
    QFETCH(qreal, distance);
    QFETCH(double, altitude);

    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    auto* const orbitVisuals = geoMap->findChild<QQuickItem*>(QStringLiteral("flyViewOrbitCircle"));
    QVERIFY2(orbitVisuals, "Orbit circle visuals not found");
    auto* const orbitCircle = qobject_cast<QGCMapCircle*>(orbitVisuals->property("mapCircle").value<QObject*>());
    QVERIFY2(orbitCircle, "Orbit QGCMapCircle not found");

    // Let the animated 2D->3D transition settle before posing the camera
    const qreal tilt = mode3D ? GeoMapCamera::kDefault3DTilt : 0.0;
    if (mode3D) {
        cam->setMode(GeoMapCamera::Mode::Mode3D);
        QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), GeoMapCamera::kDefault3DTilt, TestTimeout::mediumMs());
        QTRY_COMPARE_WITH_TIMEOUT(geoMap->property("terrainScale").toDouble(), 1.0, TestTimeout::mediumMs());
    }

    // Zoomed in so the 30 m default radius separates the center and radius handles
    cam->lookAt(kMapCenter, heading, tilt, distance);
    QVERIFY(QMetaObject::invokeMethod(orbitVisuals, "show", Q_ARG(QVariant, QVariant::fromValue(kMapCenter))));
    if (!std::isnan(altitude)) {
        orbitCircle->setCenter(QGeoCoordinate(kMapCenter.latitude(), kMapCenter.longitude(), altitude));
    }
    QVERIFY(orbitVisuals->isVisible());

    // Center the view on the circle as drawn (a floating circle renders high on
    // screen) so its handles stay clear of the Fly View toolbar at any window size
    QQuickItem* const centerHandle = findVisibleItem(_rootItem, QStringLiteral("geoMapCircleCenterHandle"));
    QVERIFY2(centerHandle, "Center drag handle not visible");
    const QPointF viewCenter(viewport->width() / 2, viewport->height() / 2);
    const double circleZ = centerHandle->property("scenePosition").value<QVector3D>().z();
    const QGeoCoordinate cameraCenter = cam->centerForCoordinateAtScreenPoint(orbitCircle->center(), viewCenter, circleZ);
    cam->setCenter(cameraCenter);

    QSignalSpy mapClickedSpy(geoMap, SIGNAL(mapClicked(QVariant)));
    QVERIFY(mapClickedSpy.isValid());

    const auto handleCenter = [viewport](QQuickItem* item) { return viewport->mapFromItem(item, QPointF(item->width() / 2, item->height() / 2)); };
    const auto toWin = [viewport](const QPointF& viewportPos) { return viewport->mapToScene(viewportPos).toPoint(); };
    const auto mouseDrag = [this, &toWin](const QPointF& from, const QPointF& to) { dragMouse(toWin(from), toWin(to)); };

    // Radius handle: drag it to where a 50 m ring's handle would be drawn
    QQuickItem* const radiusHandle = findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"));
    QVERIFY2(radiusHandle, "Radius drag handle not visible");
    constexpr double kTargetRadius = 50.0;
    const double handleZ = radiusHandle->property("scenePosition").value<QVector3D>().z();
    const auto radiusTarget = radiusHandleScreenPos(cam, orbitCircle->center(), kTargetRadius, handleZ);
    const auto radiusTolerance = radiusToleranceMeters(cam, orbitCircle->center(), kTargetRadius, handleZ);
    QVERIFY(radiusTarget.has_value());
    QVERIFY(radiusTolerance.has_value());
    mouseDrag(handleCenter(radiusHandle), *radiusTarget);
    QCOMPARE_LT(qAbs(orbitCircle->radius()->rawValue().toDouble() - kTargetRadius), *radiusTolerance);
    QCOMPARE_LT((handleCenter(radiusHandle) - *radiusTarget).manhattanLength(), kPixelTolerance);

    // Center handle: follows the cursor, keeping the circle's altitude
    const QPointF centerTarget = handleCenter(centerHandle) + QPointF(-40, 30);
    mouseDrag(handleCenter(centerHandle), centerTarget);
    QCOMPARE_LT((handleCenter(centerHandle) - centerTarget).manhattanLength(), kPixelTolerance);
    if (std::isnan(altitude)) {
        QVERIFY(std::isnan(orbitCircle->center().altitude()));
    } else {
        QCOMPARE(orbitCircle->center().altitude(), altitude);
    }

    // A floating center is anchored to the terrain by a drop line and ground
    // shadow, like the non-interactive orbit center marker
    const bool expectGroundDrop = mode3D && !std::isnan(altitude);
    auto* const dropShadow = centerHandle->findChild<QQuickItem*>(QStringLiteral("geoMapDragHandleDropShadow"));
    QVERIFY2(dropShadow, "Center handle drop shadow not found");
    QCOMPARE(dropShadow->isVisible(), expectGroundDrop);
    QCOMPARE(dropShadow->property("dropLength").toDouble() > 0.0, expectGroundDrop);
    QVERIFY2(centerHandle->property("node3D").value<QObject*>(), "Center handle has no drop line node");
    QVERIFY2(!radiusHandle->property("node3D").value<QObject*>(), "Radius handle has a drop line node");

    // Rotation arrow click flips direction
    QVERIFY(orbitCircle->clockwiseRotation());
    QQuickItem* const arrow = findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRotationIndicator"));
    QVERIFY2(arrow, "Rotation indicator not visible");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, toWin(handleCenter(arrow)));
    QTRY_VERIFY_WITH_TIMEOUT(!orbitCircle->clockwiseRotation(), TestTimeout::mediumMs());

    QCOMPARE(mapClickedSpy.count(), 0);
    QCOMPARE_LT(cam->center().distanceTo(cameraCenter), 0.01);
    QCOMPARE(cam->heading(), heading);

    // Not interactive: no handles, and the arrows no longer flip direction
    orbitCircle->setInteractive(false);
    QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"), 0));
    QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleCenterHandle"), 0));
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, toWin(handleCenter(arrow)));
    QVERIFY(!orbitCircle->clockwiseRotation());

    stopUI();
}

// Change Loiter Radius on a forward-flight (ArduPilot fixed-wing) goto: the
// loiter circle offers only the radius handle while editing, and the radius the
// guided action sends follows the drag, reverting on cancel and sticking on confirm.
void FlyViewGeoUITest::_testLoiterRadiusEdit()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    runWithMockLink([] { return MockLink::startAPMArduPlaneMockLink(); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        QVERIFY(vehicle->fixedWing());

                        const auto [viewport, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        auto* const gotoItem = geoMap->findChild<QQuickItem*>(QStringLiteral("flyViewGotoLocation"));
                        QVERIFY2(gotoItem, "Goto location marker not found");
                        auto* const loiterVisuals = geoMap->findChild<QQuickItem*>(QStringLiteral("flyViewFwdFlightGotoCircle"));
                        QVERIFY2(loiterVisuals, "Loiter circle visuals not found");
                        auto* const loiterRadius = loiterVisuals->property("radius").value<Fact*>();
                        QVERIFY2(loiterRadius, "Loiter radius Fact not found");

                        const double defaultRadius = SettingsManager::instance()->flyViewSettings()->forwardFlightGoToLocationLoiterRad()->rawValue().toDouble();
                        // Keep the vehicle clear of the instruments so the map stays put under the drags.
                        QVERIFY(waitForMapVehiclePosition(geoMap));
                        const QGeoCoordinate loiterCenter = vehicle->coordinate().atDistanceAndAzimuth(100, 90);
                        cam->lookAt(loiterCenter, 0, 0, 600);
                        QVERIFY(QMetaObject::invokeMethod(gotoItem, "show", Q_ARG(QVariant, QVariant::fromValue(loiterCenter))));
                        QTRY_VERIFY_WITH_TIMEOUT(loiterVisuals->isVisible(), TestTimeout::mediumMs());
                        QCOMPARE(loiterRadius->rawValue().toDouble(), defaultRadius);

                        // Not editing yet: the ring shows without handles
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"), 0));
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleCenterHandle"), 0));

                        const auto handleCenter = [viewport](QQuickItem* item) { return viewport->mapFromItem(item, QPointF(item->width() / 2, item->height() / 2)); };
                        const auto toWin = [viewport](const QPointF& viewportPos) { return viewport->mapToScene(viewportPos).toPoint(); };
                        double radiusTolerance = 0.0;
                        // Drags the radius handle to where a ring of targetRadius draws its handle
                        const auto dragRadiusTo = [this, cam, &handleCenter, &toWin, &radiusTolerance](QQuickItem* handle, const QGeoCoordinate& center, double targetRadius) {
                            const double handleZ = handle->property("scenePosition").value<QVector3D>().z();
                            const auto target = radiusHandleScreenPos(cam, center, targetRadius, handleZ);
                            const auto tolerance = radiusToleranceMeters(cam, center, targetRadius, handleZ);
                            QVERIFY(target.has_value());
                            QVERIFY(tolerance.has_value());
                            radiusTolerance = *tolerance;
                            dragMouse(toWin(handleCenter(handle)), toWin(*target));
                        };
                        const double editedRadius = defaultRadius + 50.0;

                        // Cancel: the drag is discarded
                        QVERIFY(QMetaObject::invokeMethod(loiterVisuals, "startLoiterRadiusEdit"));
                        QQuickItem* const radiusHandle = findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"));
                        QVERIFY2(radiusHandle, "Radius drag handle not visible while editing");
                        QVERIFY(radiusHandle->property("labelVisible").toBool());
                        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleCenterHandle"), 0), "Loiter center must not be draggable");
                        dragRadiusTo(radiusHandle, gotoItem->property("coordinate").value<QGeoCoordinate>(), editedRadius);
                        QCOMPARE_LT(qAbs(loiterRadius->rawValue().toDouble() - editedRadius), radiusTolerance);
                        QVERIFY(QMetaObject::invokeMethod(loiterVisuals, "actionCancelled"));
                        QCOMPARE(loiterRadius->rawValue().toDouble(), defaultRadius);
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"), 0));

                        // Confirm: the dragged radius is kept for the guided command
                        QVERIFY(QMetaObject::invokeMethod(loiterVisuals, "startLoiterRadiusEdit"));
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle")));
                        dragRadiusTo(radiusHandle, gotoItem->property("coordinate").value<QGeoCoordinate>(), editedRadius);
                        QVERIFY(QMetaObject::invokeMethod(loiterVisuals, "actionConfirmed"));
                        QCOMPARE_LT(qAbs(loiterRadius->rawValue().toDouble() - editedRadius), radiusTolerance);
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapCircleRadiusHandle"), 0));
                    });
}

// The Fly View map position and zoom are shared with Plan view in both
// directions via QGroundControl.flightMapPosition/Zoom
void FlyViewGeoUITest::_testMapViewSharedWithPlanView()
{
    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    // Fly -> Plan: the Plan map opens where the Fly map was left. Earlier tests
    // leave the shared position at kMapCenter, so use a center only this test sets.
    const QGeoCoordinate flyCenter(35.6812, 139.7671);
    constexpr double kFlyZoom = 15.0;
    cam->lookAt(flyCenter, 0, 0, cam->distanceForZoomLevel(kFlyZoom));

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewPlan")), "Failed to navigate to Plan view");
    QQuickItem* const planMap = findVisibleItem(_rootItem, QStringLiteral("planView_map"), TestTimeout::longMs());
    QVERIFY2(planMap, "planView_map not visible");
    QTRY_COMPARE_LT_WITH_TIMEOUT(planMap->property("center").value<QGeoCoordinate>().distanceTo(flyCenter), 1.0, TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(planMap->property("zoomLevel").toDouble() - kFlyZoom), 0.01);

    // Plan -> Fly: the Fly map picks up where the Plan map was left
    const QGeoCoordinate planCenter(47.397742, 8.545594);
    constexpr double kPlanZoom = 13.0;
    planMap->setProperty("center", QVariant::fromValue(planCenter));
    planMap->setProperty("zoomLevel", kPlanZoom);

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewFly")), "Failed to navigate to Fly view");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs()), "GeoMap 3D viewport not visible after returning to Fly view");
    QTRY_COMPARE_LT_WITH_TIMEOUT(cam->center().distanceTo(planCenter), 1.0, TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(cam->zoomLevelForDistance(cam->distance()) - kPlanZoom), 0.01);

    stopUI();
}

// The heading is shared with the Plan View map in both directions, as the position and zoom are; the 2D/3D mode and
// the tilt are each view's own
void FlyViewGeoUITest::_testHeadingSharedWithPlanViewModeAndTiltAreNot()
{
    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, flyMap, flyCamera] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    constexpr double kFlyHeading = 120.0;
    constexpr double kFlyTilt = 30.0;
    flyCamera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY(QMetaObject::invokeMethod(flyMap, "completeCameraAnimations"));
    flyCamera->setTilt(kFlyTilt);
    flyCamera->setHeading(kFlyHeading);

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewPlan")), "Failed to navigate to Plan view");
    const auto [planMap, planCamera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    QTRY_COMPARE_WITH_TIMEOUT(planCamera->heading(), kFlyHeading, TestTimeout::mediumMs());
    QCOMPARE(planCamera->mode(), GeoMapCamera::Mode::Mode2D);
    QCOMPARE(planCamera->tilt(), 0.0);

    constexpr double kPlanHeading = 250.0;
    planCamera->setHeading(kPlanHeading);

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewFly")), "Failed to navigate to Fly view");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs()), "GeoMap 3D viewport not visible after returning to Fly view");
    QTRY_COMPARE_WITH_TIMEOUT(flyCamera->heading(), kPlanHeading, TestTimeout::mediumMs());
    QCOMPARE(flyCamera->mode(), GeoMapCamera::Mode::Mode3D);
    QCOMPARE(flyCamera->tilt(), kFlyTilt);

    stopUI();
}

// A window resize keeps the displayed zoom level, so the zoom
// shared with Plan view still matches what the Fly View shows
void FlyViewGeoUITest::_testResizeKeepsSharedZoom()
{
    QVERIFY_NO_FAILURE(startUI());

    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    constexpr double kZoom = 14.0;
    cam->lookAt(kMapCenter, 0, 0, cam->distanceForZoomLevel(kZoom));
    QCOMPARE_LT(qAbs(QGroundControlQmlGlobal::flightMapZoom() - kZoom), 0.01);

    // Width, not height: in landscape the rendered scale depends on viewport width only
    const QSizeF viewportBefore = cam->viewportSize();
    _window->resize((_window->width() * 2) / 3, _window->height());
    QTRY_VERIFY_WITH_TIMEOUT(cam->viewportSize().width() < viewportBefore.width(), TestTimeout::mediumMs());

    QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(cam->zoomLevelForDistance(cam->distance()) - kZoom), 0.01, TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(QGroundControlQmlGlobal::flightMapZoom() - kZoom), 0.01);

    stopUI();
}

// The Fly map left in its tile picks up the zoom set in Plan view when it is expanded
// again, and the tile's zoom is never shared
void FlyViewGeoUITest::_testTileExitAppliesSharedZoom()
{
    // A configured video stream is what makes the Fly View show tiles
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    QVERIFY_NO_FAILURE(startUI());

    QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
    QVERIFY2(adapter, "GeoMap adapter not visible");
    const auto [viewport, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    constexpr double kFlyZoom = 15.0;
    cam->lookAt(kMapCenter, 0, 0, cam->distanceForZoomLevel(kFlyZoom));

    QVERIFY_NO_FAILURE(flyView().showVideo());
    QTRY_VERIFY_WITH_TIMEOUT(adapter->property("compact").toBool(), TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(QGroundControlQmlGlobal::flightMapZoom() - kFlyZoom), 0.01);

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewPlan")), "Failed to navigate to Plan view");
    QQuickItem* const planMap = findVisibleItem(_rootItem, QStringLiteral("planView_map"), TestTimeout::longMs());
    QVERIFY2(planMap, "planView_map not visible");
    constexpr double kPlanZoom = 13.0;
    planMap->setProperty("zoomLevel", kPlanZoom);

    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewFly")), "Failed to navigate to Fly view");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("flyViewMapTile"), TestTimeout::longMs()), "Map tile not visible after returning to Fly view");
    QVERIFY(adapter->property("compact").toBool());
    QVERIFY_NO_FAILURE(flyView().showMap());
    QTRY_VERIFY_WITH_TIMEOUT(!adapter->property("compact").toBool(), TestTimeout::mediumMs());

    QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(cam->zoomLevelForDistance(cam->distance()) - kPlanZoom), 0.01, TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(QGroundControlQmlGlobal::flightMapZoom() - kPlanZoom), 0.01);

    stopUI();
}

void FlyViewGeoUITest::_testFitRtkBase_data()
{
    QTest::addColumn<GeoMapCamera::Mode>("mode");
    QTest::addRow("2D") << GeoMapCamera::Mode::Mode2D;
    QTest::addRow("3D") << GeoMapCamera::Mode::Mode3D;
}

void FlyViewGeoUITest::_testFitRtkBase()
{
    QFETCH(GeoMapCamera::Mode, mode);
    auto* settings = SettingsManager::instance()->flyViewSettings();
    settings->showRtkBaseStation()->setRawValue(true);
    settings->keepMapCenteredOnVehicle()->setRawValue(true);
    settings->geoMapCameraMode()->setRawValue(static_cast<int>(mode));
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this, settings, mode](QPointer<MockLink>, Vehicle* vehicle) {
                        auto* adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
                        QVERIFY(adapter);
                        auto* geoMap = adapter->property("geoMap").value<QQuickItem*>();
                        QVERIFY(geoMap);
                        auto* camera = geoMap->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        QVERIFY(camera);
                        auto* const tracker = waitForMapVehiclePosition(geoMap);
                        QVERIFY(tracker);
                        QVERIFY(QMetaObject::invokeMethod(geoMap, "completeCameraAnimations"));
                        QCOMPARE(camera->mode(), mode);
                        camera->lookAt(vehicle->coordinate(), 0, mode == GeoMapCamera::Mode::Mode3D ? 35 : 0, camera->distanceForZoomLevel(16));

                        const auto coordinates = [geoMap] { return geoMap->property("rtkFitCoordinates").toList(); };
                        QVERIFY(coordinates().isEmpty());
                        const auto distance = camera->distance();
                        const auto center = camera->center();
                        QVERIFY(QMetaObject::invokeMethod(adapter, "fitRtkBase"));
                        QCOMPARE(camera->distance(), distance);
                        QCOMPARE(camera->center(), center);

                        auto* corrections = GPSManager::instance()->corrections();
                        auto source = corrections->openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("test"));
                        QVERIFY(source);
                        source->submit(GPSTest::rtcmStation1005(), GPSTest::nowMs());
                        const auto name = QStringLiteral("fitRtkBaseButton");
                        auto* button = findVisibleItem(_rootItem, name);
                        QVERIFY(button);
                        QCOMPARE(coordinates().size(), 2);
                        const auto onScreen = [camera](const QGeoCoordinate& point) {
                            const auto pixel = camera->worldToScreen(TileMath::geoToWorld(point), 0);
                            return pixel && QRectF(QPointF(), camera->viewportSize()).contains(*pixel);
                        };
                        QVERIFY(!onScreen(corrections->basePosition()));
                        QVERIFY(_clickItemAt(button, 0.5, 0.5, name));
                        QTRY_VERIFY_WITH_TIMEOUT(onScreen(corrections->basePosition()) && onScreen(vehicle->coordinate()), TestTimeout::mediumMs());
                        QCOMPARE(camera->mode(), mode);
                        QVERIFY(tracker->keepVehicleCentered());
                        QSignalSpy recenter(tracker, &MapPositionTracker::centerMap);
                        tracker->setVehicleCoordinate(vehicle->coordinate().atDistanceAndAzimuth(1, 90));
                        QVERIFY(recenter.isEmpty());
                        settings->showRtkBaseStation()->setRawValue(false);
                        QVERIFY(!button->isVisible());
                        settings->showRtkBaseStation()->setRawValue(true);
                        QVERIFY(button->isVisible());

                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        QTRY_VERIFY_WITH_TIMEOUT(adapter->property("compact").toBool(), TestTimeout::mediumMs());
                        QVERIFY(!button->isVisible() && coordinates().isEmpty());
                        QVERIFY_NO_FAILURE(flyView().showMap());
                        QTRY_VERIFY_WITH_TIMEOUT(!adapter->property("compact").toBool() && button->isVisible(), TestTimeout::mediumMs());
                        source.reset();
                        QTRY_COMPARE_WITH_TIMEOUT(corrections->state(), GPSCorrectionManager::State::Inactive, TestTimeout::mediumMs());
                        QVERIFY(!button->isVisible() && coordinates().isEmpty());
                    });
}

void FlyViewGeoUITest::_testCenterRtkBaseWithoutVehicle()
{
    SettingsManager::instance()->flyViewSettings()->showRtkBaseStation()->setRawValue(true);
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(!MultiVehicleManager::instance()->activeVehicle());
    auto* adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
    QVERIFY(adapter);
    auto* camera = adapter->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY(camera);
    auto* corrections = GPSManager::instance()->corrections();
    auto source = corrections->openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("test"));
    QVERIFY(source);
    source->submit(GPSTest::rtcmStation1005(), GPSTest::nowMs());
    const auto name = QStringLiteral("fitRtkBaseButton");
    auto* button = findVisibleItem(_rootItem, name);
    QVERIFY(button);
    QCOMPARE(button->property("text").toString(), QStringLiteral("Center Base"));
    camera->lookAt(kMapCenter, 0, 0, camera->distanceForZoomLevel(15));
    const double distance = camera->distance();
    QVERIFY(_clickItemAt(button, 0.5, 0.5, name));
    QVERIFY(corrections->basePosition().isValid());
    QCOMPARE_LT(camera->center().distanceTo(corrections->basePosition()), 0.01);
    QCOMPARE(camera->distance(), distance);
    source.reset();
    QTRY_VERIFY_WITH_TIMEOUT(!button->isVisible(), TestTimeout::mediumMs());
    stopUI();
}

void FlyViewGeoUITest::_testFitAirborneRtkVehicle()
{
    auto* settings = SettingsManager::instance()->flyViewSettings();
    settings->showRtkBaseStation()->setRawValue(true);
    settings->geoMapCameraMode()->setRawValue(static_cast<int>(GeoMapCamera::Mode::Mode3D));
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink> link, Vehicle* vehicle) {
                        auto* adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
                        QVERIFY(adapter && link);
                        auto* map = adapter->property("geoMap").value<QQuickItem*>();
                        QVERIFY(map);
                        auto* camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        auto* path = map->findChild<GeoMapProjectedPath*>(QStringLiteral("rtkBaseLine"));
                        auto* pin = map->findChild<GeoMapItem*>(QStringLiteral("rtkBaseMarker"));
                        auto* home = map->findChild<GeoMapItem*>(QStringLiteral("launchMarker"));
                        auto* aircraft = qobject_cast<GeoMapItem*>(findItem(map, QStringLiteral("flyViewVehicleMarker")));
                        QVERIFY(camera && path && pin && home && aircraft);
                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->homePosition().isValid() && vehicle->coordinate().isValid(), TestTimeout::longMs());

                        const auto launch = vehicle->homePosition();
                        const auto ecef = GPSProtocolMath::toEcef({launch.latitude(), launch.longitude(), launch.altitude()});
                        auto source = GPSManager::instance()->corrections()->openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("test"));
                        QVERIFY(source);
                        source->submit(GPSTest::rtcmEcefStation(qRound64(ecef.x * 1e4), qRound64(ecef.y * 1e4), qRound64(ecef.z * 1e4)), GPSTest::nowMs());
                        QTRY_VERIFY_WITH_TIMEOUT(pin->isVisible() && path->projected(), TestTimeout::mediumMs());
                        QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
                        const auto target = launch.atDistanceAndAzimuth(30, 90);
                        // Fit synchronously before the next mock position puts the vehicle back on the ground.
                        mavlink_message_t position{};
                        mavlink_msg_global_position_int_pack(vehicle->id(), vehicle->defaultComponentId(), &position, 1, qRound(target.latitude() * 1e7),
                                                             qRound(target.longitude() * 1e7), qRound((launch.altitude() + 150) * 1000), 150000, 0, 0, 0, 0);
                        auto* protocol = MAVLinkProtocol::instance();
                        emit protocol->messageReceived(link, position);
                        QCOMPARE_LT(vehicle->coordinate().distanceTo(target), 0.1);
                        QCOMPARE_LT(qAbs(vehicle->coordinate().altitude() - launch.altitude() - 150), 0.01);
                        camera->lookAt(target, 0, 55, 1000);
                        QVERIFY(QMetaObject::invokeMethod(adapter, "fitRtkBase"));
                        QCOMPARE(camera->tilt(), 55.);
                        QCOMPARE(path->screenPoints().size(), 2);
                        const auto anchor = [map](GeoMapItem* marker) { return marker->mapToItem(map, marker->anchorPoint()); };
                        QVERIFY(aircraft->projected() && map->boundingRect().contains(anchor(aircraft)));
                        QVERIFY(pin->projected() && map->boundingRect().contains(anchor(pin)));
                        QCOMPARE_LT(QLineF(anchor(aircraft), path->screenPoints().last().toPointF()).length(), 0.01);
                        QCOMPARE_LT(QLineF(anchor(pin), path->screenPoints().first().toPointF()).length(), 0.01);
                        QCOMPARE_LT(QLineF(anchor(pin), anchor(home)).length(), 0.01);
                        // Both labels must also clear a vehicle parked at the launch point.
                        const auto* baseLabel = findItem(pin, QStringLiteral("geoMapPinLabel"));
                        const auto* homeLabel = findItem(home, QStringLiteral("geoMapPinLabel"));
                        QVERIFY(baseLabel && homeLabel);
                        const auto baseRect = baseLabel->mapRectToItem(map, baseLabel->boundingRect());
                        const auto homeRect = homeLabel->mapRectToItem(map, homeLabel->boundingRect());
                        QVERIFY(!baseRect.intersects(homeRect));
                        const auto parked = aircraft->boundingRect().translated(anchor(home) - aircraft->anchorPoint());
                        QVERIFY(!baseRect.intersects(parked) && !homeRect.intersects(parked));
                        source->submit(GPSTest::rtcmStation1005(), GPSTest::nowMs());
                        QTRY_VERIFY_WITH_TIMEOUT(pin->rotation() == 0 && home->rotation() == 0, TestTimeout::mediumMs());
                        QCOMPARE(pin->property("stemExtension").toDouble(), 0.0);
                        QCOMPARE(home->property("stemExtension").toDouble(), 0.0);
                    });
}

void FlyViewGeoUITest::_testKeepCenteredAirborneVehicleAtViewportCenter_data()
{
    QTest::addColumn<GeoMapCamera::Mode>("mode");
    QTest::addColumn<qreal>("tilt");
    QTest::addColumn<qreal>("distance");
    QTest::addColumn<bool>("zoomCapped");
    QTest::addColumn<qreal>("altitude");
    QTest::addColumn<bool>("overSlope");
    QTest::addColumn<qreal>("heading");
    QTest::addRow("2D") << GeoMapCamera::Mode::Mode2D << 0.0 << 300.0 << false << 100.0 << false << 0.0;
    // #15741: the ground point under the vehicle was centered instead
    QTest::addRow("3D tilted") << GeoMapCamera::Mode::Mode3D << 55.0 << 300.0 << false << 100.0 << false << 0.0;
    // The camera must stop before it passes an airborne vehicle
    QTest::addRow("3D close zoom capped") << GeoMapCamera::Mode::Mode3D << 55.0 << 50.0 << true << 100.0 << false << 0.0;
    // The cap is far out, where the near plane has receded past the fixed clearance
    QTest::addRow("3D steep tilt high vehicle") << GeoMapCamera::Mode::Mode3D << 85.0 << 50.0 << false << 1500.0 << false << 0.0;
    // The pivot settles to the terrain under the solved center, which a slope puts at another height
    QTest::addRow("3D over sloped terrain") << GeoMapCamera::Mode::Mode3D << 55.0 << 300.0 << false << 800.0 << true << 0.0;
    // At the cap the vehicle is close to the eye, so a small pivot mismatch along the slope is many pixels
    QTest::addRow("3D close zoom along slope") << GeoMapCamera::Mode::Mode3D << 55.0 << 50.0 << false << 550.0 << true << 90.0;
}

void FlyViewGeoUITest::_testKeepCenteredAirborneVehicleAtViewportCenter()
{
    QFETCH(GeoMapCamera::Mode, mode);
    QFETCH(qreal, tilt);
    QFETCH(qreal, distance);
    QFETCH(bool, zoomCapped);
    QFETCH(qreal, altitude);
    QFETCH(bool, overSlope);
    QFETCH(qreal, heading);
    auto* settings = SettingsManager::instance()->flyViewSettings();
    settings->keepMapCenteredOnVehicle()->setRawValue(true);
    settings->geoMapCameraMode()->setRawValue(static_cast<int>(mode));
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this, tilt, distance, zoomCapped, altitude, overSlope, heading](QPointer<MockLink> link, Vehicle* vehicle) {
                        auto* adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
                        QVERIFY(adapter && link);
                        auto* map = adapter->property("geoMap").value<QQuickItem*>();
                        QVERIFY(map);
                        auto* camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        auto* aircraft = qobject_cast<GeoMapItem*>(findItem(map, QStringLiteral("flyViewVehicleMarker")));
                        QVERIFY(camera && aircraft);
                        QVERIFY(waitForMapVehiclePosition(map));
                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->homePosition().isValid(), TestTimeout::longMs());
                        QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
                        const auto launch = vehicle->homePosition();
                        camera->lookAt(launch, heading, tilt, distance);
                        const auto offCenter = [map, aircraft] { return QLineF(aircraft->mapToItem(map, aircraft->anchorPoint()), map->boundingRect().center()).length(); };
                        const auto viewDepth = [camera, aircraft] {
                            return QVector3D::dotProduct(aircraft->scenePosition() - camera->scenePosition(), camera->sceneRotation().rotatedVector(QVector3D(0, 0, -1)));
                        };
                        // Checked synchronously, before the next mock position puts the vehicle back on the ground
                        const auto sendAirbornePosition = [link, vehicle, &launch, altitude](const QGeoCoordinate& coordinate) {
                            mavlink_message_t position{};
                            mavlink_msg_global_position_int_pack(
                                vehicle->id(), vehicle->defaultComponentId(), &position, 1, qRound(coordinate.latitude() * 1e7), qRound(coordinate.longitude() * 1e7),
                                qRound((launch.altitude() + altitude) * 1000), qRound(altitude * 1000), 0, 0, 0, 0);
                            auto* protocol = MAVLinkProtocol::instance();
                            emit protocol->messageReceived(link, position);
                        };

                        auto* positionTracker = map->property("positionTracker").value<MapPositionTracker*>();
                        auto* patchModel = map->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
                        QVERIFY(positionTracker && patchModel);

                        const auto target = overSlope ? UnitTestTerrainData::linearSlopeRegion.center() : launch.atDistanceAndAzimuth(30, 90);
                        sendAirbornePosition(target);
                        QCOMPARE_LT(vehicle->coordinate().distanceTo(target), 0.1);
                        QVERIFY(aircraft->projected());
                        QCOMPARE_LT(offCenter(), 1.0);
                        if (overSlope) {
                            // Re-sent while waiting for terrain tiles: MockLink's own position reports would move the vehicle home
                            const auto heldOverSlope = [&] {
                                sendAirbornePosition(target);
                                return (patchModel->terrainDataHeightAt(camera->center()) > 100) && (offCenter() < 1.0);
                            };
                            QTRY_VERIFY_WITH_TIMEOUT(heldOverSlope(), TestTimeout::longMs());
                        }
                        QCOMPARE_GT(viewDepth(), camera->clipNear());

                        // The centering offset depends on tilt and terrain scale, so a mode switch recenters a hovering vehicle
                        const auto startMode = camera->mode();
                        for (const auto switchedMode : {(startMode == GeoMapCamera::Mode::Mode3D) ? GeoMapCamera::Mode::Mode2D : GeoMapCamera::Mode::Mode3D, startMode}) {
                            camera->setMode(switchedMode);
                            QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
                            QVERIFY(aircraft->projected());
                            QCOMPARE_LT(offCenter(), 1.0);
                        }

                        // At the zoom cap the vehicle is close to the eye, where any pivot mismatch left by the solve shows the most
                        camera->setDistance(distance);
                        QCOMPARE_LT(offCenter(), 1.0);

                        // The offset also turns with heading, as during the compass button's heading animation
                        camera->setHeading(camera->heading() + 30);
                        QCOMPARE_LT(offCenter(), 1.0);

                        // Refined terrain moves the camera pivot, so the follow target is solved again
                        QSignalSpy centerSpy(positionTracker, &MapPositionTracker::centerMap);
                        emit patchModel->terrainDataChanged();
                        QVERIFY(!centerSpy.isEmpty());
                        QVERIFY(centerSpy.last().at(2).toBool());

                        if (zoomCapped) {
                            QVERIFY(camera->distance() > distance);
                            camera->setDistance(distance);
                            QVERIFY(camera->distance() > distance);
                            QCOMPARE_LT(offCenter(), 1.0);

                            // The 3D model keeps its apparent size at its own depth, well short of the capped look-at distance
                            auto* model = aircraft->node3D();
                            QVERIFY(model);
                            const qreal depth = viewDepth();
                            QCOMPARE_LT(depth, camera->distance() / 2);
                            const qreal apparentPixels = model->property("scale").value<QVector3D>().x() * 100 / (depth * camera->unitsPerPixelAtUnitDistance());
                            QCOMPARE_LT(qAbs(apparentPixels - aircraft->property("size").toReal()), 0.5);

                            // The cap must hold against the lower pivot the camera settles to at the new center
                            auto* scene = map->findChild<QObject*>(QStringLiteral("geoMapScene"));
                            QVERIFY(scene);
                            const qreal verticalScale = scene->property("verticalScale").toReal();
                            camera->setCenterElevation(camera->centerElevation() + (60.0 * verticalScale));
                            camera->setDistance(distance);
                            sendAirbornePosition(target.atDistanceAndAzimuth(20, 0));
                            QVERIFY(aircraft->projected());
                            QCOMPARE_LT(offCenter(), 1.0);

                            const auto trackedBeforeBiasChange = map->property("_trackedVehicleCoordinate").value<QGeoCoordinate>();
                            const qreal distanceBeforeBiasChange = camera->distance();
                            const qreal terrainBias = map->property("_homeTerrainBias").toReal();
                            const qreal markerTerrainBias = aircraft->property("_homeTerrainBias").toReal();
                            QVERIFY(map->setProperty("_homeTerrainBias", terrainBias + 50.0));
                            QVERIFY(aircraft->setProperty("_homeTerrainBias", markerTerrainBias + 50.0));
                            const auto trackedAfterBiasChange = map->property("_trackedVehicleCoordinate").value<QGeoCoordinate>();
                            QCOMPARE_LT(qAbs(trackedAfterBiasChange.altitude() - trackedBeforeBiasChange.altitude() - 50.0), 0.01);
                            QVERIFY(camera->distance() > distanceBeforeBiasChange + 50.0);
                            QVERIFY(aircraft->projected());
                            QCOMPARE_LT(offCenter(), 1.0);

                            // Re-anchoring changes verticalScale, so the follow target is solved again
                            QSignalSpy originSpy(scene, SIGNAL(sceneOriginChanged()));
                            camera->setCenter(QGeoCoordinate(80.0, target.longitude()));
                            QVERIFY(!originSpy.isEmpty());
                            QVERIFY(aircraft->projected());
                            QCOMPARE_LT(offCenter(), 1.0);

                            positionTracker->pauseFollowing();
                            camera->setDistance(distance);
                            QCOMPARE(camera->distance(), distance);
                            const auto centerBeforePausedBiasChange = camera->center();
                            QVERIFY(map->setProperty("_homeTerrainBias", terrainBias + 100.0));
                            QCOMPARE(camera->center(), centerBeforePausedBiasChange);
                            QCOMPARE(camera->distance(), distance);
                        }
                    });
}

void FlyViewGeoUITest::_testZoomToMissionFromVehicle_data()
{
    QTest::addColumn<bool>("inTile");

    QTest::addRow("full view") << false;
    // The fit must survive the swap back to the full view
    QTest::addRow("tile") << true;
}

// A mission downloaded from the vehicle zooms the map to show it
void FlyViewGeoUITest::_testZoomToMissionFromVehicle()
{
    QFETCH(bool, inTile);

    // A configured video stream is what makes the Fly View show tiles
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    if (inTile) {
        videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    }

    runWithMockLink([] { return MockLink::startPX4MockLinkWithMission(); },
                    [this, inTile](QPointer<MockLink>, Vehicle* vehicle) {
                        QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
                        QVERIFY2(adapter, "GeoMap adapter not visible");
                        auto* const planController = adapter->property("planMasterController").value<PlanMasterController*>();
                        QVERIFY2(planController, "Fly View PlanMasterController not found");
                        const auto [viewport, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        // Zoom out after initial centering so only the mission fit can bring the camera back in.
                        QVERIFY(waitForMapVehiclePosition(geoMap));
                        constexpr double kFarZoom = 5.0;
                        cam->lookAt(vehicle->coordinate(), 0, 0, cam->distanceForZoomLevel(kFarZoom));

                        if (inTile) {
                            QVERIFY_NO_FAILURE(flyView().showVideo());
                            QTRY_VERIFY_WITH_TIMEOUT(adapter->property("compact").toBool(), TestTimeout::mediumMs());
                        }

                        // Widgets over the right half of the map: the mission is to be fit to the half they leave free. The tile's
                        // map is fit as it is, and shows the same region once it is the full view again.
                        const QRectF leftHalf(0, 0, cam->viewportSize().width() / 2, cam->viewportSize().height());
                        if (!inTile) {
                            QVERIFY(adapter->setProperty("viewportRect", leftHalf));
                        }

                        QSignalSpy newItemsSpy(planController->missionController(), &MissionController::newItemsFromVehicle);
                        vehicle->missionManager()->loadFromVehicle();
                        QVERIFY(newItemsSpy.wait(TestTimeout::longMs()));

                        // Where the mission is drawn: the rectangle around its items, null if one of them is not on the map
                        QmlObjectListModel* const visualItems = planController->missionController()->visualItems();
                        int coordinateItems = 0;
                        const auto missionOnScreen = [&] {
                            QPolygonF points;
                            for (int i = 1; i < visualItems->count(); i++) {
                                const auto* const item = visualItems->value<VisualMissionItem*>(i);
                                if (!item->specifiesCoordinate() || item->isStandaloneCoordinate()) {
                                    continue;
                                }
                                const auto projected = cam->worldToScreen(TileMath::geoToWorld(item->coordinate()));
                                if (!projected) {
                                    return QRectF();
                                }
                                points.append(*projected);
                            }
                            coordinateItems = points.count();
                            return points.boundingRect();
                        };
                        const auto describe = [](const QRectF& mission, const QRectF& area) {
                            return QStringLiteral("Mission at %1,%2 %3x%4, free area %5,%6 %7x%8")
                                .arg(mission.x())
                                .arg(mission.y())
                                .arg(mission.width())
                                .arg(mission.height())
                                .arg(area.x())
                                .arg(area.y())
                                .arg(area.width())
                                .arg(area.height());
                        };

                        if (inTile) {
                            // The small map shows the mission in its middle: it is fit to the map it is, not to the full view's
                            // free area
                            QTRY_COMPARE_GT_WITH_TIMEOUT(cam->zoomLevelForDistance(cam->distance()), kFarZoom + 5.0, TestTimeout::mediumMs());
                            QVERIFY(QMetaObject::invokeMethod(geoMap, "completeCameraAnimations"));
                            const QRectF tileMap(QPointF(0, 0), cam->viewportSize());
                            const QRectF missionInTile = missionOnScreen();
                            QVERIFY2(tileMap.contains(missionInTile), qPrintable(describe(missionInTile, tileMap)));
                            QVERIFY2(QLineF(missionInTile.center(), tileMap.center()).length() < 3.0, qPrintable(describe(missionInTile, tileMap)));

                            QVERIFY_NO_FAILURE(flyView().showMap());
                            QTRY_VERIFY_WITH_TIMEOUT(!adapter->property("compact").toBool(), TestTimeout::mediumMs());
                        }

                        // The mission fills the view: fitted well past the far zoom, every item in the part of the map that the
                        // Fly View widgets leave free
                        QTRY_COMPARE_GT_WITH_TIMEOUT(cam->zoomLevelForDistance(cam->distance()), kFarZoom + 5.0, TestTimeout::mediumMs());
                        const QRectF freeArea = inTile ? QRectF(QPointF(0, 0), cam->viewportSize()) : leftHalf;
                        const QRectF mission = missionOnScreen();
                        QVERIFY2(freeArea.adjusted(-2, -2, 2, 2).contains(mission), qPrintable(describe(mission, freeArea)));
                        QCOMPARE_GT(coordinateItems, 1);
                    });
}

void FlyViewGeoUITest::_testOverlappingMarkersPicker_data()
{
    QTest::addColumn<bool>("mode3D");

    QTest::addRow("2D collapses") << false;
    QTest::addRow("3D keeps every marker") << true;
}

// Waypoint markers drawn on top of each other open a picker listing them all;
// only top-down 2D collapses them into one marker
void FlyViewGeoUITest::_testOverlappingMarkersPicker()
{
    QFETCH(bool, mode3D);

    runWithMockLink(
        [] { return MockLink::startPX4MockLinkWithMission(); },
        [this, mode3D](QPointer<MockLink>, Vehicle* vehicle) {
            QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
            QVERIFY2(adapter, "GeoMap adapter not visible");
            auto* const planController = adapter->property("planMasterController").value<PlanMasterController*>();
            QVERIFY2(planController, "Fly View PlanMasterController not found");
            const auto [viewport, geoMap, cam] = flyView().geoMap();
            QVERIFY_NO_FAILURE();
            QVERIFY(waitForMapVehiclePosition(geoMap));

            // Completing the initial plan download refits the view, which would undo the zoom below
            QTRY_VERIFY_WITH_TIMEOUT(vehicle->initialPlanRequestComplete(), TestTimeout::longMs());
            QSignalSpy newItemsSpy(planController->missionController(), &MissionController::newItemsFromVehicle);
            vehicle->missionManager()->loadFromVehicle();
            QVERIFY(newItemsSpy.wait(TestTimeout::longMs()));

            QmlObjectListModel* const visualItems = planController->missionController()->visualItems();
            int waypointCount = 0;
            int firstWaypointSequence = -1;
            for (int i = 0; i < visualItems->count(); i++) {
                const auto* const item = visualItems->value<VisualMissionItem*>(i);
                if (item->isSimpleItem() && item->specifiesCoordinate()) {
                    waypointCount++;
                    if (firstWaypointSequence < 0) {
                        firstWaypointSequence = item->sequenceNumber();
                    }
                }
            }
            QCOMPARE_GT(waypointCount, 1);

            const qreal tilt = mode3D ? GeoMapCamera::kDefault3DTilt : 0.0;
            if (mode3D) {
                cam->setMode(GeoMapCamera::Mode::Mode3D);
                QTRY_COMPARE_WITH_TIMEOUT(cam->tilt(), GeoMapCamera::kDefault3DTilt, TestTimeout::mediumMs());
                QTRY_COMPARE_WITH_TIMEOUT(geoMap->property("terrainScale").toDouble(), 1.0, TestTimeout::mediumMs());
            }
            // Zoomed far out the whole mission draws within a pixel
            cam->lookAt(vehicle->coordinate(), 0, tilt, cam->distanceForZoomLevel(3));

            // Loaded markers are only item children of the map, not QObject children
            const auto markers = [geoMap] {
                QList<QQuickItem*> result;
                QList<QQuickItem*> pending{geoMap};
                while (!pending.isEmpty()) {
                    QQuickItem* const item = pending.takeLast();
                    if ((item->objectName() == QStringLiteral("geoMapWaypointMarker")) && item->property("hasMarker").toBool()) {
                        result.append(item);
                    }
                    pending.append(item->childItems());
                }
                return result;
            };
            const auto visibleMarkers = [&markers] {
                QList<QQuickItem*> result;
                for (QQuickItem* marker : markers()) {
                    if (marker->isVisible()) {
                        result.append(marker);
                    }
                }
                return result;
            };
            QTRY_COMPARE_WITH_TIMEOUT(static_cast<int>(markers().size()), waypointCount, TestTimeout::longMs());

            if (mode3D) {
                QTRY_COMPARE_WITH_TIMEOUT(static_cast<int>(visibleMarkers().size()), waypointCount, TestTimeout::mediumMs());
                for (QQuickItem* marker : markers()) {
                    QVERIFY(!marker->property("grouped").toBool());
                }
            } else {
                const auto groupingState = [cam, geoMap, &markers] {
                    QString state;
                    QDebug debug(&state);
                    debug.nospace() << "mode=" << static_cast<int>(cam->mode()) << " tilt=" << cam->tilt() << " terrainScale=" << geoMap->property("terrainScale").toDouble();
                    for (QQuickItem* marker : markers()) {
                        const auto* const item = marker->property("item").value<VisualMissionItem*>();
                        const QPointF point = marker->mapToItem(geoMap, marker->property("anchorPoint").toPointF());
                        debug << " | seq=" << (item ? item->sequenceNumber() : -1) << " visible=" << marker->isVisible() << " projected=" << marker->property("projected").toBool()
                              << " collapsed=" << marker->property("collapsed").toBool() << " grouped=" << marker->property("grouped").toBool() << " point=" << point
                              << " radius=" << (marker->property("smallIndicatorSize").toDouble() / 2);
                    }
                    return state;
                };
                QTRY_VERIFY2_WITH_TIMEOUT(visibleMarkers().size() == 1, qPrintable(groupingState()), TestTimeout::mediumMs());
                QVERIFY(visibleMarkers().first()->property("grouped").toBool());
            }

            const QString markerName = QStringLiteral("geoMapWaypointMarker");
            QVERIFY(_clickItemAt(visibleMarkers().first(), 0.5, 0.5, markerName));
            QQuickItem* pickerList = findVisibleItem(_rootItem, QStringLiteral("missionItemSelectionList"));
            QVERIFY2(pickerList, "Mission item picker not shown for overlapping markers");

            // A zoom without a press outside (wheel, pinch) moves the markers away from the anchor
            cam->setDistance(cam->distance() * 0.9);
            QTRY_VERIFY_WITH_TIMEOUT(!findVisibleItem(_rootItem, QStringLiteral("missionItemSelectionList"), 0), TestTimeout::mediumMs());

            QVERIFY(_clickItemAt(visibleMarkers().first(), 0.5, 0.5, markerName));
            pickerList = findVisibleItem(_rootItem, QStringLiteral("missionItemSelectionList"));
            QVERIFY2(pickerList, "Mission item picker not reopened after zoom");
            QCOMPARE(pickerList->property("count").toInt(), waypointCount);

            // Picking an item asks to make it the current waypoint
            QVERIFY(clickButton(QStringLiteral("missionItemSelection_%1").arg(firstWaypointSequence)));
            QTRY_VERIFY_WITH_TIMEOUT(!findVisibleItem(_rootItem, QStringLiteral("missionItemSelectionList"), 0), TestTimeout::mediumMs());
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("guidedActionConfirmButton")), "Set waypoint confirmation not shown");
        });
}

// A loiter item of the vehicle's mission shows its circle and direction, which only Plan View edits
void FlyViewGeoUITest::_testMissionLoiterCircleIsNotEditable()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    // Only a vehicle that flies forward circles a loiter point
    runWithMockLink([] { return MockLink::startAPMArduPlaneMockLink(MockConfiguration::OptionPreloadMission); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        QVERIFY(vehicle->fixedWing());
                        QQuickItem* const adapter = findVisibleItem(_rootItem, QStringLiteral("flyViewMapAdapter"), TestTimeout::longMs());
                        QVERIFY2(adapter, "GeoMap adapter not visible");
                        auto* const planController = adapter->property("planMasterController").value<PlanMasterController*>();
                        QVERIFY2(planController, "Fly View PlanMasterController not found");
                        const auto [viewport, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        QVERIFY(waitForMapVehiclePosition(geoMap));

                        // Completing the initial plan download refits the view, which would undo the camera pose below
                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->initialPlanRequestComplete(), TestTimeout::longMs());
                        QSignalSpy newItemsSpy(planController->missionController(), &MissionController::newItemsFromVehicle);
                        vehicle->missionManager()->loadFromVehicle();
                        QVERIFY(newItemsSpy.wait(TestTimeout::longMs()));

                        QmlObjectListModel* const visualItems = planController->missionController()->visualItems();
                        SimpleMissionItem* loiter = nullptr;
                        for (int i = visualItems->count() - 1; (i > 0) && !loiter; i--) {
                            auto* const item = visualItems->value<SimpleMissionItem*>(i);
                            if (item && item->specifiesCoordinate() && !item->isTakeoffItem()) {
                                loiter = item;
                            }
                        }
                        QVERIFY2(loiter, "The vehicle's mission has no waypoint to loiter at");
                        constexpr double radius = 80.0;
                        loiter->setCommand(MAV_CMD_NAV_LOITER_UNLIM);
                        loiter->setRadius(radius);
                        QVERIFY(loiter->showLoiterRadius());
                        cam->lookAt(loiter->coordinate(), 0, 0, 1500);

                        const QString arrowName = QStringLiteral("geoMapCircleRotationIndicator");
                        QQuickItem* const arrow = findVisibleItem(geoMap, arrowName, TestTimeout::longMs());
                        QVERIFY2(arrow, "The loiter circle is not shown");
                        QVERIFY2(!findVisibleItem(geoMap, QStringLiteral("geoMapCircleRadiusHandle"), 0), "The loiter radius can be dragged in Fly View");
                        QVERIFY(_clickItemAt(arrow, 0.5, 0.5, arrowName));
                        QCOMPARE(loiter->loiterRadius(), radius);
                    });
}

// The vehicle marker draws an arrow at each gimbal's azimuth, turned with the map, while the setting is on
void FlyViewGeoUITest::_testVehicleMarkerGimbalAzimuth()
{
    Fact* const showAzimuth = SettingsManager::instance()->gimbalControllerSettings()->showAzimuthIndicatorOnMap();
    showAzimuth->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableGimbal); },
                    [this, showAzimuth](QPointer<MockLink>, Vehicle* vehicle) {
                        const QString arrowName = QStringLiteral("geoMapVehicleGimbalAzimuth");
                        QQuickItem* const arrow = findVisibleItem(_rootItem, arrowName, TestTimeout::longMs());
                        QVERIFY2(arrow, "Gimbal azimuth arrow not visible");

                        const auto [viewport, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        Gimbal* const gimbal = vehicle->gimbalController()->activeGimbal();
                        QVERIFY2(gimbal, "No active gimbal");

                        constexpr double kCameraHeading = 90.0;
                        cam->setHeading(kCameraHeading);
                        QTRY_COMPARE_WITH_TIMEOUT(arrow->rotation(), gimbal->absoluteYaw()->rawValue().toDouble() + kCameraHeading + 180.0, TestTimeout::mediumMs());

                        showAzimuth->setRawValue(false);
                        QVERIFY2(!findVisibleItem(_rootItem, arrowName, 0), "Gimbal azimuth arrow visible with the setting off");
                    });
}

// Vehicle markers are labeled with the vehicle id once more than one vehicle is connected
void FlyViewGeoUITest::_testVehicleMarkerLabelsWithSeveralVehicles()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        const QString labelName = QStringLiteral("geoMapVehicleLabel");
                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->coordinate().isValid(), TestTimeout::mediumMs());
                        QVERIFY2(!findVisibleItem(_rootItem, labelName, 0), "Vehicle label visible with a single vehicle");

                        MultiVehicleManager* const vehicleManager = MultiVehicleManager::instance();
                        QVERIFY(connectAdditionalVehicle([] { return MockLink::startPX4MockLink(); }).first);
                        QCOMPARE(vehicleManager->vehicles()->count(), 2);

                        QStringList expectedLabels;
                        for (int i = 0; i < vehicleManager->vehicles()->count(); i++) {
                            expectedLabels.append(QStringLiteral("Vehicle %1").arg(vehicleManager->vehicles()->value<Vehicle*>(i)->id()));
                        }
                        expectedLabels.sort();
                        // Walks the visual tree: Repeater delegates are not QObject children of the window content
                        const std::function<void(const QQuickItem*, QStringList&)> collectLabels = [&collectLabels, &labelName](const QQuickItem* item, QStringList& labels) {
                            if (!item->isVisible()) {
                                return;
                            }
                            if (item->objectName() == labelName) {
                                labels.append(item->property("text").toString());
                            }
                            const auto children = item->childItems();
                            for (const QQuickItem* const child : children) {
                                collectLabels(child, labels);
                            }
                        };
                        const auto visibleLabels = [this, &collectLabels] {
                            QStringList labels;
                            collectLabels(_rootItem, labels);
                            labels.sort();
                            return labels;
                        };
                        QTRY_COMPARE_WITH_TIMEOUT(visibleLabels(), expectedLabels, TestTimeout::mediumMs());
                    });
}
