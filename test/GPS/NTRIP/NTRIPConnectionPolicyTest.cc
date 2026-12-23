#include "NTRIPConnectionPolicyTest.h"

using namespace GPSTest;

void NTRIPConnectionPolicyTest::_vehicleGateWaitsForAVehicle()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());

    // The connection is on and says what it waits for; it can be stopped like a reconnect that is due.
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(10)));
    QVERIFY(attempts.hosts.isEmpty());

    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 1);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    manager.shutdown();
}

void NTRIPConnectionPolicyTest::_vehicleGateHoldsThroughAShortLoss()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    const QPointer<MockNTRIPTransport> stream = attempts.latest;

    // A link that drops and comes back does not restart the stream.
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VEHICLE_HOLD - std::chrono::milliseconds(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    manager.setVehicleConnected(true);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(stream->stopCount, 0);
    QCOMPARE(attempts.hosts.size(), 1);

    // Without a vehicle for the whole hold, counted from when the last one left, the stream ends.
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VEHICLE_HOLD - std::chrono::milliseconds(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QVERIFY(!stream || stream->stopCount == 1);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(10)));
    QCOMPARE(attempts.hosts.size(), 1);

    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 2);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    manager.shutdown();
}

void NTRIPConnectionPolicyTest::_vehicleGateCountsAReceiver()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    manager.setReceiverConnected(true);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // Either one keeps the stream open without the other.
    manager.setVehicleConnected(true);
    manager.setReceiverConnected(false);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    manager.setReceiverConnected(true);
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(attempts.hosts.size(), 1);

    manager.setReceiverConnected(false);
    QVERIFY(scheduler.advanceBy(VEHICLE_HOLD));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    manager.shutdown();
}

void NTRIPConnectionPolicyTest::_vehicleGateFollowsTheOption()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto configuration = mockCasterConfiguration();
    initialize(manager, configuration);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // Turned on without a vehicle, it ends the stream as any settings change does: the hold is for a lost link.
    configuration.requireVehicle = true;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QCOMPARE(attempts.hosts.size(), 1);

    configuration.requireVehicle = false;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(attempts.hosts.size(), 2);
    manager.shutdown();
}

void NTRIPConnectionPolicyTest::_vehicleGateWaitsInsteadOfRetrying()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    NTRIPAttempts attempts(manager);
    initialize(manager, vehicleGateConfiguration());
    _fail(attempts.latest, QStringLiteral("unreachable"));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(attempts.hosts.size(), 2);

    // A connection that fails while no vehicle is connected is not opened again for none.
    manager.setVehicleConnected(false);
    _fail(attempts.latest, QStringLiteral("unreachable"));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(10)));
    QCOMPARE(attempts.hosts.size(), 2);

    // The next vehicle starts the connection anew, with the first delay after a failure.
    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 3);
    _fail(attempts.latest, QStringLiteral("unreachable"));
    QVERIFY(manager.statusMessage().contains(QStringLiteral("in 1s: unreachable")));
    manager.shutdown();
}

void NTRIPConnectionPolicyTest::_vehicleAndNetworkAvailability_data()
{
    QTest::addColumn<bool>("networkFirst");
    QTest::addColumn<bool>("disableGate");
    QTest::newRow("vehicle-first") << false << false;
    QTest::newRow("network-first") << true << false;
    QTest::newRow("option-disabled-offline") << false << true;
}

void NTRIPConnectionPolicyTest::_vehicleAndNetworkAvailability()
{
    QFETCH(bool, networkFirst);
    QFETCH(bool, disableGate);
    ManualScheduler scheduler;
    FakeNetworkMonitor network(true);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    NTRIPAttempts attempts(manager);
    manager.setVehicleConnected(true);
    initialize(manager, vehicleGateConfiguration());
    network.setHasNetwork(false);
    _fail(attempts.latest, QStringLiteral("offline"));
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VEHICLE_HOLD));
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    if (networkFirst) {
        network.setHasNetwork(true);
        QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    } else {
        if (disableGate) {
            manager.setConfiguration(mockCasterConfiguration());
            QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
        } else {
            manager.setVehicleConnected(true);
        }
        QCOMPARE(manager.statusMessage(), QStringLiteral("Waiting for network"));
    }
    QCOMPARE(attempts.hosts.size(), 1);
    network.setHasNetwork(true);
    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 2);
}

void NTRIPConnectionPolicyTest::_vehicleLostDuringBackoff()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());
    _fail(attempts.latest, QStringLiteral("unreachable"));
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QCOMPARE(attempts.hosts.size(), 1);
    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 2);
}

UT_REGISTER_TEST_LIGHTWEIGHT(NTRIPConnectionPolicyTest)
