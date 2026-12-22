#include "GPSBaseStationMapTest.h"

#include <chrono>

#include "LinkConfiguration.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "Qml/Support/GPSBaseStationMapFixture.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"

using namespace std::chrono_literals;

namespace {

void reportBaseline(Vehicle& vehicle)
{
    vehicle.gpsFactGroup()->handleMessage(&vehicle, GPSTest::gpsRtkMessage());
}

}  // namespace

void GPSBaseStationMapTest::_stationVisibility()
{
    GPSTest::BaseStationMapFixture map;
    QVERIFY2(map.open(false), qPrintable(map.engine.lastError()));
    QVERIFY(!map.pin->isVisible() && !map.pin->coordinate().isValid());

    map.showBase->setRawValue(true);
    QVERIFY(map.pin->isVisible() && map.pin->projected());
    QCOMPARE(map.pin->coordinate(), map.stream.corrections.basePosition());
    QCOMPARE(map.pin->property("label").toString(), QStringLiteral("B"));
    QVERIFY(map.path->coordinates().isEmpty() && !map.label->isVisible());
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(map.path->projected(), TestTimeout::mediumMs());
    QCOMPARE(map.path->coordinates().size(), 2);
    const auto ground = map.path->coordinates().first().value<QGeoCoordinate>();
    QCOMPARE(ground.latitude(), map.pin->coordinate().latitude());
    QCOMPARE(ground.longitude(), map.pin->coordinate().longitude());
    QCOMPARE(ground.altitude(), map.surface.terrainHeightAt(map.pin->coordinate()));
    QCOMPARE(map.path->coordinates().last().value<QGeoCoordinate>(), vehicle->coordinate());
    QVERIFY(!map.label->isVisible());

    QVERIFY(map.overlay->setProperty("pipMode", true));
    QVERIFY(!map.pin->isVisible() && map.path->coordinates().isEmpty());
    QVERIFY(map.overlay->setProperty("pipMode", false));
    QVERIFY(map.pin->isVisible() && map.path->projected());
    QVERIFY(map.stream.streamFor(61s, {{1077, 8}}));
    QVERIFY(!map.pin->isVisible() && map.path->coordinates().isEmpty());
    QVERIFY(map.publish(GPSTest::rtcmStation1005()));
    QVERIFY(map.pin->isVisible());
    QVERIFY(map.publish(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 4095})));
    QVERIFY(!map.pin->isVisible() && map.path->coordinates().isEmpty());
    QVERIFY(map.publish(GPSTest::rtcmStation1006()));
    QVERIFY(map.pin->isVisible());
    QCOMPARE(map.pin->property("label").toString(), QStringLiteral("V"));
    QCOMPARE(map.pin->coordinate(), map.stream.corrections.basePosition());
    QVERIFY(map.stream.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QVERIFY(!map.pin->isVisible() && map.path->coordinates().isEmpty());
}

void GPSBaseStationMapTest::_baselineProjection()
{
    GPSTest::BaseStationMapFixture map;
    QVERIFY2(map.open(), qPrintable(map.engine.lastError()));
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(map.path->projected(), TestTimeout::mediumMs());
    reportBaseline(*vehicle);
    QVERIFY(map.label->isVisible());
    QCOMPARE(map.label->property("text").toString(), QStringLiteral("5.00 m"));
    const auto labelCentered = [&map]() {
        const auto midpoint = (map.path->screenPoints().first().toPointF() + map.path->screenPoints().last().toPointF()) / 2;
        const auto center = map.label->position() + QPointF(map.label->width(), map.label->height()) / 2;
        return QLineF(midpoint, center).length() < 0.01;
    };
    QVERIFY(labelCentered());
    map.camera.setViewportSize(QSizeF(50, 35));
    QVERIFY(map.line->isVisible() && map.pin->isVisible() && !map.label->isVisible());
    map.camera.setViewportSize(QSizeF(1000, 700));
    QVERIFY(map.label->isVisible() && labelCentered());
    map.camera.setMode(GeoMapCamera::Mode::Mode3D);
    map.camera.lookAt(map.pin->coordinate(), 0, 35, 8000000);
    QVERIFY(map.path->projected() && map.label->isVisible());
    QVERIFY(labelCentered());

    // The base is behind the camera. Only the part of the line in front of it can be drawn.
    map.camera.lookAt(vehicle->coordinate(), 0, 60, 300);
    QVERIFY(!map.pin->projected());
    QCOMPARE(map.path->screenPoints().size(), 1);
    QVERIFY(map.line->isVisible() && !map.label->isVisible());
}

void GPSBaseStationMapTest::_referenceChanges()
{
    GPSTest::BaseStationMapFixture map;
    QVERIFY2(map.open(), qPrintable(map.engine.lastError()));
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(map.path->projected(), TestTimeout::mediumMs());
    reportBaseline(*vehicle);
    QVERIFY(map.label->isVisible());

    // A different source can report exactly the same station and coordinates.
    map.stream.source.reset();
    map.stream.source = map.stream.corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    QVERIFY(map.publish(GPSTest::rtcmStation1005()));
    QVERIFY(map.line->isVisible() && !map.label->isVisible());
    reportBaseline(*vehicle);
    QVERIFY(map.label->isVisible());

    // A handover and return between refreshes also invalidates the old report.
    map.stream.submit(GPSTest::rtcmStation1006());
    QVERIFY(map.publish(GPSTest::rtcmStation1005()));
    QVERIFY(map.line->isVisible() && !map.label->isVisible());
    reportBaseline(*vehicle);
    QVERIFY(map.label->isVisible());

    // A fresh report arriving inside the refresh window belongs to the new source.
    map.stream.source.reset();
    map.stream.source = map.stream.corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    map.stream.submit(GPSTest::rtcmStation1005());
    QVERIFY(map.stream.scheduler.advanceBy(50ms));
    reportBaseline(*vehicle);
    QVERIFY(!map.label->isVisible());
    QVERIFY(map.stream.scheduler.advanceBy(50ms));
    QVERIFY(map.label->isVisible());
    QCOMPARE(map.label->property("text").toString(), QStringLiteral("5.00 m"));
}

void GPSBaseStationMapTest::_linkAvailability()
{
    GPSTest::BaseStationMapFixture map;
    QVERIFY2(map.open(), qPrintable(map.engine.lastError()));
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(map.path->projected(), TestTimeout::mediumMs());
    reportBaseline(*vehicle);
    auto* manager = vehicle->vehicleLinkManager();
    auto* config = manager->primaryLinkConfiguration();
    QVERIFY(config);
    config->setHighLatency(true);
    QVERIFY(map.path->coordinates().isEmpty() && !map.label->isVisible());
    config->setHighLatency(false);
    QVERIFY(map.label->isVisible());

    auto* primary = qobject_cast<MockLink*>(manager->primaryLink().lock().get());
    QVERIFY(primary);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    primary->setCommLost(true);
    QTRY_VERIFY_WITH_TIMEOUT(manager->communicationLost(), VehicleLinkManager::kTestCommLostDetectionTimeoutMs);
    QVERIFY(map.pin->isVisible() && map.path->coordinates().isEmpty() && !map.label->isVisible());
    primary->setCommLost(false);
    QTRY_VERIFY_WITH_TIMEOUT(!manager->communicationLost(), VehicleLinkManager::kTestCommLostDetectionTimeoutMs);
    QVERIFY(map.line->isVisible() && !map.label->isVisible());
    reportBaseline(*vehicle);
    QVERIFY(map.label->isVisible());
}

void GPSBaseStationMapTest::_activeVehicleAndExpiry()
{
    GPSTest::BaseStationMapFixture map;
    QVERIFY2(map.open(), qPrintable(map.engine.lastError()));
    auto* first = createMockLinkAndWaitForVehicle();
    QVERIFY(first);
    QTRY_VERIFY_WITH_TIMEOUT(map.path->projected(), TestTimeout::mediumMs());
    reportBaseline(*first);
    QVERIFY(map.label->isVisible());
    const auto [second, mock] = createAdditionalMockVehicle(QStringLiteral("Second"));
    QVERIFY(second && mock);
    auto* vehicles = MultiVehicleManager::instance();
    vehicles->setActiveVehicle(second);
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), second, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(second->coordinate().isValid() && map.path->projected(), TestTimeout::mediumMs());
    QCOMPARE(map.path->coordinates().last().value<QGeoCoordinate>(), second->coordinate());
    reportBaseline(*first);
    QVERIFY(!map.label->isVisible());
    reportBaseline(*second);
    QVERIFY(map.label->isVisible());
    vehicles->setActiveVehicle(first);
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), first, TestTimeout::mediumMs());
    QVERIFY(!map.label->isVisible());
    reportBaseline(*first);
    QVERIFY(map.label->isVisible());

    // What the vehicle's fact group does once its RTK telemetry expires. The correction source stays fresh. The fact
    // group reports changed values once a second.
    first->gpsFactGroup()->rtkBaseline()->setRawValue(qQNaN());
    QTRY_VERIFY_WITH_TIMEOUT(!map.label->isVisible(), TestTimeout::mediumMs());
    QVERIFY(map.pin->isVisible() && map.line->isVisible());
}

UT_REGISTER_TEST(GPSBaseStationMapTest, TestLabel::Integration, TestLabel::Vehicle)
