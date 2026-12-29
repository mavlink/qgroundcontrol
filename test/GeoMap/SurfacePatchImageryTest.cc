#include "SurfacePatchImageryTest.h"

#include <QtCore/QBuffer>
#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "Fact.h"
#include "Fixtures/CannedNetwork.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "QGCMapEngine.h"
#include "QGCMapUrlEngine.h"
#include "SettingsManager.h"
#include "SurfacePatchModel.h"
#include "UnitTestTileGenerator.h"

namespace {

const QGeoCoordinate kCenter(47.3977419, 8.5455938);
constexpr QSizeF kViewport(800, 600);

// The unit-test tile generator serves a placeholder image on every cache miss
QString mapType()
{
    const QStringList elevationTypes = UrlFactory::getElevationProviderTypes();
    for (const QString& type : UrlFactory::getProviderTypes()) {
        if (!elevationTypes.contains(type)) {
            return type;
        }
    }
    return QString();
}

void attach(SurfacePatchModel& model, GeoScene& scene, GeoMapCamera& camera)
{
    camera.setViewportSize(kViewport);
    camera.lookAt(kCenter, 0, 0, 2000);
    scene.setCamera(&camera);
    model.setScene(&scene);
    model.drainUpdates();
}

int rowsWithImage(const SurfacePatchModel& model)
{
    int count = 0;
    for (int row = 0; row < model.rowCount(); row++) {
        if (!model.data(model.index(row), SurfacePatchModel::TileImageRole).value<QImage>().isNull()) {
            count++;
        }
    }
    return count;
}

int rowsReportingImage(const SurfacePatchModel& model)
{
    int count = 0;
    for (int row = 0; row < model.rowCount(); row++) {
        if (model.data(model.index(row), SurfacePatchModel::HasTileImageRole).toBool()) {
            count++;
        }
    }
    return count;
}

}  // namespace

void SurfacePatchImageryTest::_imagesArriveForAllPatches()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    attach(model, scene, camera);
    model.setMapType(type);

    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());
}

void SurfacePatchImageryTest::_emptyMapTypeDisablesImagery()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    attach(model, scene, camera);
    model.setMapType(type);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());

    // Clearing the map type drops all imagery and stops requesting
    model.setMapType(QString());
    QCOMPARE(rowsWithImage(model), 0);

    // Patch churn with imagery disabled stays image-free
    camera.setCenter(QGeoCoordinate(47.42, 8.58));
    model.drainUpdates();
    QCOMPARE(rowsWithImage(model), 0);
}

void SurfacePatchImageryTest::_mapTypeSwitchRefetches()
{
    const QStringList elevationTypes = UrlFactory::getElevationProviderTypes();
    QStringList types;
    for (const QString& type : UrlFactory::getProviderTypes()) {
        if (!elevationTypes.contains(type)) {
            types.append(type);
        }
        if (types.count() == 2) {
            break;
        }
    }
    QVERIFY2(types.count() == 2, "need two non-elevation map providers");

    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    attach(model, scene, camera);
    model.setMapType(types.first());
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());

    // Provider switch clears delivered images, then refetches for the new provider
    model.setMapType(types.last());
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());
    QCOMPARE(model.mapType(), types.last());
}

void SurfacePatchImageryTest::_fallbackCoversLodChanges()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    attach(model, scene, camera);
    model.setMapType(type);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());

    // Zoom in (LOD refines): every new patch lies inside previously imaged
    // ground and must immediately drape an ancestor fallback -- no flash
    camera.setDistance(500);
    model.drainUpdates();
    QCOMPARE_GT(model.rowCount(), 0);
    QCOMPARE(rowsReportingImage(model), model.rowCount());
    QCOMPARE(rowsWithImage(model), model.rowCount());

    // Zoom back out to the original LOD: the retired originals revive from
    // the cache without any new fetch
    camera.setDistance(2000);
    model.drainUpdates();
    QCOMPARE_GT(model.rowCount(), 0);
    QCOMPARE(rowsReportingImage(model), model.rowCount());

    // Coarsen further: patches over previously seen ground composite their
    // cached children. Edge patches cover never-seen ground and legitimately
    // have no fallback source, so only partial coverage is guaranteed.
    camera.setDistance(4000);
    model.drainUpdates();
    QCOMPARE_GT(model.rowCount(), 0);
    QCOMPARE_GT(rowsReportingImage(model), 0);
    QCOMPARE(rowsWithImage(model), rowsReportingImage(model));
}

void SurfacePatchImageryTest::_imagesRecoverAfterGestureChurn()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    attach(model, scene, camera);
    model.setMapType(type);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());

    // Drag-like camera motion: per-frame poses with the event loop pumped
    // between frames, so async image deliveries and cancellations interleave
    // with patch churn mid-gesture (a settled-pose test never sees this).
    // Path mirrors the field report: tilt down to max oblique, zoom out,
    // rotate, pan, zoom back in.
    struct Pose
    {
        QGeoCoordinate center;
        qreal heading;
        qreal tilt;
        qreal distance;
    };

    const QGeoCoordinate kPanned(kCenter.latitude() + 0.05, kCenter.longitude() + 0.05);
    const QList<Pose> waypoints = {
        {kCenter, 0, 0, 2000},   {kCenter, 0, GeoMapCamera::kMaxTilt, 2000}, {kCenter, 0, GeoMapCamera::kMaxTilt, 200000}, {kPanned, 180, GeoMapCamera::kMaxTilt, 200000},
        {kPanned, 180, 70, 500},
    };
    constexpr int kStepsPerSegment = 30;
    for (int seg = 1; seg < waypoints.count(); seg++) {
        const Pose& from = waypoints[seg - 1];
        const Pose& to = waypoints[seg];
        for (int step = 1; step <= kStepsPerSegment; step++) {
            const qreal t = qreal(step) / kStepsPerSegment;
            const QGeoCoordinate center(
                from.center.latitude() + ((to.center.latitude() - from.center.latitude()) * t), from.center.longitude() + ((to.center.longitude() - from.center.longitude()) * t));
            camera.lookAt(
                center, from.heading + ((to.heading - from.heading) * t), from.tilt + ((to.tilt - from.tilt) * t), from.distance * std::pow(to.distance / from.distance, t));
            QCoreApplication::processEvents();  // one frame: deliveries land mid-gesture
        }
        // Camera stops: every patch must end up imaged. A row whose
        // hasTileImage never turns true renders the dark loading fallback
        // forever - the visible "hole" from the field report.
        model.drainUpdates();
        QTRY_COMPARE_WITH_TIMEOUT(rowsReportingImage(model), model.rowCount(), TestTimeout::longMs());
        QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::longMs());
    }
}

void SurfacePatchImageryTest::_imagesRecoverAfterTransientOutage()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    CannedNetworkAccessManager nam;  // must outlive the model: its TileImageSource borrows the manager
    nam.answers = QList<CannedAnswer>(10000, CannedAnswer{.error = QNetworkReply::HostNotFoundError});
    SurfacePatchModel model;
    model.setTileImageNetworkManager(&nam);
    attach(model, scene, camera);
    model.setMapType(type);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());

    // Transient imagery outage: cache lookups miss and the network fallback
    // fails while a pan brings in new patches (the field scenario: gesture
    // during flaky connectivity)
    UnitTestTileGenerator::setForcedMissCount(10000);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    // Fetch failures must be visible without logging configuration; repeats
    // within the throttle window stay at debug
    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));
    camera.setCenter(QGeoCoordinate(kCenter.latitude() + 0.02, kCenter.longitude() + 0.02));
    model.drainUpdates();
    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(model.pendingImageCount(), 0, TestTimeout::longMs());  // all outage-era requests resolved
    QCOMPARE_GT(nam.requestCount, 0);
    QCOMPARE_LT(rowsWithImage(model), model.rowCount());                             // the outage left imageless patches
    verifyExpectedLogMessage();
    // Outage ends with the camera at rest: every resident patch must still
    // end up imaged. A row stuck without image (or fallback) renders the dark
    // loading fallback forever - the visible "hole" from the field report.
    UnitTestTileGenerator::setForcedMissCount(0);
    QTRY_COMPARE_WITH_TIMEOUT(rowsReportingImage(model), model.rowCount(), TestTimeout::longMs());
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::longMs());
}

void SurfacePatchImageryTest::_tilesTheServerDoesNotHaveAreNotAskedForAgain()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    GeoMapCamera camera;
    GeoScene scene;
    CannedNetworkAccessManager nam;  // HTTP 404 for every tile
    SurfacePatchModel model;
    model.setTileImageNetworkManager(&nam);
    UnitTestTileGenerator::setForcedMissCount(10000);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("no imagery")));
    attach(model, scene, camera);
    model.setMapType(type);
    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(model.pendingImageCount(), 0, 10000);
    verifyExpectedLogMessage();

    // They stay in view, and nothing is left to retry
    QCOMPARE_GT(nam.requestCount, 0);
    QCOMPARE(model.imagesAwaitingRetry(), 0);
}

void SurfacePatchImageryTest::_importedTilesShowAtOnce()
{
    const QString type = QStringLiteral("MBTiles Imported");
    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    UnitTestTileGenerator::setForcedMissCount(10000);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    attach(model, scene, camera);
    model.setMapType(type);
    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(model.pendingImageCount(), 0, 10000);
    QCOMPARE(rowsWithImage(model), 0);

    // The cache has the tiles from here on
    UnitTestTileGenerator::setForcedMissCount(0);
    QGCMapEngine* const mapEngine = getQGCMapEngine();
    emit mapEngine->tilesChanged(type);
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), 5000);
}

void SurfacePatchImageryTest::_changedSourceShowsItsTilesOnly()
{
    const auto tileOfColor = [](Qt::GlobalColor color) {
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(color);
        QByteArray body;
        QBuffer buffer(&body);
        (void) buffer.open(QIODevice::WriteOnly);
        (void) image.save(&buffer, "PNG");
        return body;
    };
    const auto rowsOfColor = [](const SurfacePatchModel& model, Qt::GlobalColor color) {
        int count = 0;
        for (int row = 0; row < model.rowCount(); row++) {
            const QImage image = model.data(model.index(row), SurfacePatchModel::TileImageRole).value<QImage>();
            count += (!image.isNull() && (image.pixelColor(0, 0) == QColor(color))) ? 1 : 0;
        }
        return count;
    };
    Fact* const customUrl = SettingsManager::instance()->appSettings()->customURL();
    customUrl->setRawValue(QStringLiteral("https://a.example/{z}/{x}/{y}.png"));

    // Every tile comes from the network, which answers in the color of the source
    UnitTestTileGenerator::setForcedMissCount(10000);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    CannedNetworkAccessManager nam;  // must outlive the model: its TileImageSource borrows the manager
    nam.body = tileOfColor(Qt::red);
    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    model.setTileImageNetworkManager(&nam);
    attach(model, scene, camera);
    model.setMapType(QStringLiteral("CustomURL Custom"));
    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(rowsOfColor(model, Qt::red), model.rowCount(), TestTimeout::mediumMs());

    nam.body = tileOfColor(Qt::blue);
    customUrl->setRawValue(QStringLiteral("https://b.example/{z}/{x}/{y}.png"));
    QTRY_COMPARE_WITH_TIMEOUT(rowsOfColor(model, Qt::blue), model.rowCount(), TestTimeout::mediumMs());
}

void SurfacePatchImageryTest::_enteredTokenLoadsTheTilesInView()
{
    Fact* const token = SettingsManager::instance()->appSettings()->tiandituToken();
    token->setRawValue(QString());
    UnitTestTileGenerator::setForcedMissCount(10000);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    CannedNetworkAccessManager nam;  // must outlive the model: its TileImageSource borrows the manager
    nam.body = UnitTestTileGenerator::syntheticImageTileData();
    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel model;
    model.setTileImageNetworkManager(&nam);
    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("access token is not set")));
    attach(model, scene, camera);
    model.setMapType(QStringLiteral("TianDiTu Road"));
    QCOMPARE_GT(model.rowCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(model.pendingImageCount(), 0, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(rowsWithImage(model), 0);

    token->setRawValue(QStringLiteral("token"));
    QTRY_COMPARE_WITH_TIMEOUT(rowsWithImage(model), model.rowCount(), TestTimeout::mediumMs());
}

UT_REGISTER_TEST(SurfacePatchImageryTest)
