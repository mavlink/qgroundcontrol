#include "NTRIPConnectedVehiclesTest.h"

#include "ManualScheduler.h"
#include "MultiVehicleManager.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIPManager.h"
#include "NTRIPVehicleGgaSource.h"

void NTRIPConnectedVehiclesTest::_streamFollowsLiveVehicles()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPVehicleGgaSource source(&scheduler);
    source.attach(&manager);
    auto configuration = GPSTest::mockCasterConfiguration();
    configuration.requireVehicle = true;
    manager.setConfiguration(configuration);
    auto* const first = GPSTest::injectMockTransport(manager, true);
    manager.init();
    QVERIFY(MultiVehicleManager::instance()->offlineEditingVehicle());
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(first->startCount, 0);

    QVERIFY(createMockLinkAndWaitForVehicle());
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Connected, TestTimeout::mediumMs());
    QCOMPARE(first->startCount, 1);
    disconnectAllLinks();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(10)));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    auto* const second = GPSTest::injectMockTransport(manager, true);
    QVERIFY(createMockLinkAndWaitForVehicle(QStringLiteral("Replacement")));
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Connected, TestTimeout::mediumMs());
    QCOMPARE(second->startCount, 1);
}

UT_REGISTER_TEST(NTRIPConnectedVehiclesTest, TestLabel::Integration, TestLabel::Vehicle)
