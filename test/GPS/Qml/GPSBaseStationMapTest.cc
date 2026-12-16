#include "GPSBaseStationMapTest.h"

#include <chrono>

#include "Corrections/Support/CorrectionFixture.h"
#include "Fixtures/RAIIFixtures.h"
#include "FlyViewSettings.h"
#include "GeoMapCamera.h"
#include "GeoMapItem.h"
#include "GeoMapProjectedPath.h"
#include "GeoScene.h"
#include "LinkConfiguration.h"
#include "MultiVehicleManager.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "SurfacePatchModel.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"

void GPSBaseStationMapTest::_selectedStationAndActiveVehicle()
{
    using namespace std::chrono_literals;
    TestFixtures::SettingsFixture saved;
    auto* const showBase = SettingsManager::instance()->flyViewSettings()->showRtkBaseStation();
    saved.setFactValue(showBase, false);
    saved.setFactValue(SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits(), UnitsSettings::HorizontalDistanceUnitsMeters);
    GPSTest::CorrectionFixture fixture;
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(1000, 700));
    camera.lookAt(QGeoCoordinate(32, 35), 0, 0, 8000000);
    GeoScene scene;
    scene.setCamera(&camera);
    SurfacePatchModel surface;
    surface.setScene(&scene);
    GPSTest::QmlWindowFixture window(1000, 700);
    GPSTest::QmlEngine engine;
    auto overlay = engine.create(
        QUrl(QStringLiteral("qrc:/qml/QGroundControl/FlyView/FlyViewGeoBaseStation.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("scene"), QVariant::fromValue(&scene)},
         {QStringLiteral("surfaceModel"), QVariant::fromValue(&surface)},
         {QStringLiteral("isSatelliteMap"), false},
         {QStringLiteral("corrections"), QVariant::fromValue(&fixture.corrections)}});
    QVERIFY2(overlay, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* pin = overlay->findChild<GeoMapItem*>(QStringLiteral("rtkBaseMarker"));
    auto* path = overlay->findChild<GeoMapProjectedPath*>(QStringLiteral("rtkBaseLine"));
    auto* label = overlay->findChild<QQuickItem*>(QStringLiteral("rtkBaselineLabel"));
    QVERIFY(pin && path && label);
    fixture.submit(GPSTest::rtcmStation1005());
    QVERIFY(GPSTest::advanceDiagnostics(fixture.scheduler));
    QVERIFY(!pin->isVisible() && !pin->coordinate().isValid());

    showBase->setRawValue(true);
    QVERIFY(pin->isVisible());
    QVERIFY(pin->projected());
    QCOMPARE(pin->coordinate(), fixture.corrections.basePosition());
    QVERIFY(path->coordinates().isEmpty());
    QVERIFY(!label->isVisible());

    auto* first = createMockLinkAndWaitForVehicle();
    QVERIFY(first);
    QTRY_VERIFY_WITH_TIMEOUT(first->coordinate().isValid(), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(path->projected(), TestTimeout::mediumMs());
    QCOMPARE(path->coordinates().size(), 2);
    QCOMPARE(path->coordinates().first().value<QGeoCoordinate>(), pin->coordinate());
    QCOMPARE(path->coordinates().last().value<QGeoCoordinate>(), first->coordinate());
    QVERIFY(!label->isVisible());

    // The label comes from the receiver even when the map distance is very different.
    first->gpsFactGroup()->setLiveUpdates(true);
    mavlink_gps_rtk_t rtk{};
    rtk.baseline_a_mm = 5000;
    mavlink_message_t message{};
    mavlink_msg_gps_rtk_encode(1, 1, &message, &rtk);
    first->gpsFactGroup()->handleMessage(first, message);
    QVERIFY(label->isVisible());
    QCOMPARE(label->property("text").toString(), QStringLiteral("5.00 m"));
    const auto labelCentered = [path, label]() {
        const auto midpoint = (path->screenPoints().first().toPointF() + path->screenPoints().last().toPointF()) / 2;
        const auto center = label->position() + QPointF(label->width(), label->height()) / 2;
        return QLineF(midpoint, center).length() < 0.01;
    };
    QVERIFY(labelCentered());
    camera.setMode(GeoMapCamera::Mode::Mode3D);
    camera.lookAt(pin->coordinate(), 0, 35, 8000000);
    QVERIFY(path->projected() && label->isVisible());
    QVERIFY(labelCentered());

    auto* link = first->vehicleLinkManager()->primaryLinkConfiguration();
    QVERIFY(link);
    link->setHighLatency(true);
    QVERIFY(path->coordinates().isEmpty() && !label->isVisible());
    link->setHighLatency(false);
    QVERIFY(label->isVisible());
    const auto [second, mock] = createAdditionalMockVehicle(QStringLiteral("Second"));
    QVERIFY(second && mock);
    MultiVehicleManager::instance()->setActiveVehicle(second);
    QTRY_VERIFY_WITH_TIMEOUT(second->coordinate().isValid() && path->projected() && !label->isVisible(), TestTimeout::mediumMs());
    QCOMPARE(path->coordinates().last().value<QGeoCoordinate>(), second->coordinate());

    QVERIFY(overlay->setProperty("pipMode", true));
    QVERIFY(!pin->isVisible() && path->coordinates().isEmpty());
    QVERIFY(overlay->setProperty("pipMode", false));
    QVERIFY(pin->isVisible() && path->projected());
    QVERIFY(fixture.streamFor(60s, {{1077, 8}}));
    QVERIFY(!pin->isVisible() && path->coordinates().isEmpty());
    fixture.submit(GPSTest::rtcmStation1005());
    QVERIFY(GPSTest::advanceDiagnostics(fixture.scheduler));
    QVERIFY(pin->isVisible());
    fixture.submit(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 4095}));
    QVERIFY(GPSTest::advanceDiagnostics(fixture.scheduler));
    QVERIFY(!pin->isVisible() && path->coordinates().isEmpty());
    fixture.submit(GPSTest::rtcmStation1006());
    QVERIFY(GPSTest::advanceDiagnostics(fixture.scheduler));
    QVERIFY(pin->isVisible());
    QCOMPARE(pin->coordinate(), fixture.corrections.basePosition());
    QVERIFY(fixture.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QVERIFY(!pin->isVisible() && path->coordinates().isEmpty());
}

UT_REGISTER_TEST(GPSBaseStationMapTest, TestLabel::Integration, TestLabel::Vehicle)
