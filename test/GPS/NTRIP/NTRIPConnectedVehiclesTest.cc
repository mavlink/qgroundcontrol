#include "NTRIPConnectedVehiclesTest.h"

#include "ManualScheduler.h"
#include "MultiVehicleManager.h"
#include "NTRIP/Support/NTRIPTestBase.h"
#include "NTRIPManager.h"
#include "NTRIPVehicleGgaSource.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

void NTRIPConnectedVehiclesTest::_streamFollowsLiveVehicles()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPVehicleGgaSource source(&scheduler);
    source.attach(&manager);
    manager.setConfiguration(GPSTest::vehicleGateConfiguration());
    auto* const first = GPSTest::injectMockTransport(manager, true);
    manager.init();
    QVERIFY(MultiVehicleManager::instance()->offlineEditingVehicle());
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(first->startCount, 0);

    QVERIFY(createMockLinkAndWaitForVehicle());
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Connected, TestTimeout::mediumMs());
    QCOMPARE(first->startCount, 1);
    disconnectAllLinks();
    QVERIFY(scheduler.advanceBy(GPSTest::VEHICLE_HOLD));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    auto* const second = GPSTest::injectMockTransport(manager, true);
    QVERIFY(createMockLinkAndWaitForVehicle(QStringLiteral("Replacement")));
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Connected, TestTimeout::mediumMs());
    QCOMPARE(second->startCount, 1);
}

void NTRIPConnectedVehiclesTest::_lastLiveVehicleControlsStreaming()
{
    using Status = NTRIPManager::ConnectionStatus;
    auto* first = createMockLinkAndWaitForVehicle();
    QVERIFY(first);
    QTRY_VERIFY_WITH_TIMEOUT(first->isInitialConnectComplete(), TestTimeout::mediumMs());
    const auto firstLink = first->vehicleLinkManager()->primaryLink().lock();
    QVERIFY(firstLink);
    const auto [second, mock] = createAdditionalMockVehicle(QStringLiteral("Second"));
    QVERIFY(second && second != first && mock);
    const auto* links = second->vehicleLinkManager();

    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPVehicleGgaSource source(&scheduler);
    source.attach(&manager);
    GPSTest::NTRIPAttempts attempts(manager, true);
    GPSTest::initialize(manager, GPSTest::vehicleGateConfiguration());
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    mock->setCommLost(true);
    QTRY_VERIFY_WITH_TIMEOUT(links->communicationLost(), VehicleLinkManager::kTestCommLostDetectionTimeoutMs);
    QVERIFY(scheduler.advanceBy(GPSTest::VEHICLE_HOLD));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(attempts.hosts.size(), 1);

    firstLink->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(MultiVehicleManager::instance()->vehicles()->count(), 1, TestTimeout::mediumMs());
    QVERIFY(scheduler.advanceBy(GPSTest::VEHICLE_HOLD));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    mock->setCommLost(false);
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Connected, TestTimeout::mediumMs());
    QCOMPARE(attempts.hosts.size(), 2);
}

UT_REGISTER_TEST(NTRIPConnectedVehiclesTest, TestLabel::Integration, TestLabel::Vehicle)
