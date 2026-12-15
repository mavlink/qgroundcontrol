#include "NTRIPDataUsageTest.h"

#include <QtTest/QSignalSpy>

#include "NTRIP/Support/ScriptedNTRIPCaster.h"
#include "NTRIPHttpSession.h"

using namespace GPSTest;

namespace {

constexpr qint64 MB = 1'000'000;
const QString kStoppedAtOneMB = QStringLiteral("Stopped at the data limit of 1 MB");

/// mockCasterConfiguration() for a connection that may use @a megabytes.
NTRIPManager::Configuration dataCapConfiguration(quint32 megabytes)
{
    NTRIPManager::Configuration configuration = mockCasterConfiguration();
    configuration.dataCapMB = megabytes;
    return configuration;
}

/// @a bytes arrive over @a transport and reach its manager.
void receive(MockNTRIPTransport* transport, qint64 bytes)
{
    transport->simulateData(bytes);
    deliverQueuedCalls();
}

}  // namespace

void NTRIPDataUsageTest::_receiveToTheLimit(MockNTRIPTransport* transport, qint64 bytes)
{
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("stopped at the data limit")));
    receive(transport, bytes);
    verifyExpectedLogMessage();
}

void NTRIPDataUsageTest::_dataLimitWarning()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, dataCapConfiguration(1));
    QSignalSpy warning(&manager, &NTRIPManager::dataLimitWarningChanged);
    receive(attempts.latest, 799999);
    QVERIFY(!manager.dataLimitWarning());
    QCOMPARE(warning.size(), 0);
    receive(attempts.latest, 1);
    QVERIFY(manager.dataLimitWarning());
    QCOMPARE(warning.size(), 1);
    receive(attempts.latest, 100000);
    QCOMPARE(warning.size(), 1);
    for (const quint32 limit : {2u, 1u, 0u, 1u}) {
        manager.setConfiguration(dataCapConfiguration(limit));
        QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
        QCOMPARE(manager.dataLimitWarning(), limit == 1);
    }
    QCOMPARE(attempts.hosts.size(), 1);
    _receiveToTheLimit(attempts.latest, 100000);
    QVERIFY(!manager.dataLimitWarning());
    QCOMPARE(warning.size(), 6);
    manager.retryNTRIP();
    QVERIFY(!manager.dataLimitWarning());
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.00 of 1 MB"));
}

void NTRIPDataUsageTest::_dataCapEndsTheConnection()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    initialize(manager, dataCapConfiguration(1));
    const QPointer<MockNTRIPTransport> stream = attempts.latest;

    // What arrives counts whether or not it holds a correction: the limit is on what the link carries.
    receive(stream, MB - 1);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.99 of 1 MB"));
    QCOMPARE(manager.connectionStats()->bytesReceived(), quint64(0));
    _receiveToTheLimit(stream, 1);
    QCOMPARE(manager.connectionStatus(), Status::Error);
    QCOMPARE(manager.dataUsage(), QStringLiteral("1.00 of 1 MB"));
    QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
    QVERIFY(!stream || stream->stopCount == 1);

    // It stays ended: nothing reconnects.
    QVERIFY(scheduler.advanceBy(std::chrono::hours(1)));
    QCOMPARE(attempts.hosts.size(), 1);
    QCOMPARE(manager.connectionStatus(), Status::Error);
}

void NTRIPDataUsageTest::_dataCapCountsOneRunOfTheConnection()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    NTRIPAttempts attempts(manager, true);
    auto configuration = dataCapConfiguration(1);
    configuration.requireVehicle = true;
    initialize(manager, configuration);

    // A reconnect is the same run of the connection, and so is the wait for the next vehicle.
    receive(attempts.latest, 400000);
    _fail(attempts.latest, QStringLiteral("dropped"), NTRIPError::ServerDisconnected);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(attempts.hosts.size(), 2);
    receive(attempts.latest, 400000);
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(10)));
    QVERIFY(manager.dataLimitWarning());
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 3);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    receive(attempts.latest, 200000 - 1);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    _receiveToTheLimit(attempts.latest, 1);
    QCOMPARE(manager.connectionStatus(), Status::Error);
    QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
}

void NTRIPDataUsageTest::_dataCapEndsWithConnectOrAHigherCap_data()
{
    // What is done once the connection has ended at 1 MB, and how much more may then arrive: -1 when it stays ended
    // and 0 without a limit.
    QTest::addColumn<int>("action");
    QTest::addColumn<qint64>("allowance");
    QTest::newRow("retry") << 0 << MB;
    QTest::newRow("off-and-on") << 1 << MB;
    // What has arrived stays counted: a limit of 3 MB leaves two more.
    QTest::newRow("limit-raised") << 2 << 2 * MB;
    QTest::newRow("limit-removed") << 3 << qint64(0);
    QTest::newRow("another-setting") << 4 << qint64(-1);
}

void NTRIPDataUsageTest::_dataCapEndsWithConnectOrAHigherCap()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(int, action);
    QFETCH(qint64, allowance);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto configuration = dataCapConfiguration(1);
    initialize(manager, configuration);
    _receiveToTheLimit(attempts.latest, MB);
    QCOMPARE(manager.connectionStatus(), Status::Error);

    switch (action) {
    case 0:
        manager.retryNTRIP();
        break;
    case 1:
        configuration.enabled = false;
        manager.setConfiguration(configuration);
        QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
        QCOMPARE(manager.connectionStatus(), Status::Disconnected);
        configuration.enabled = true;
        break;
    case 2:
        configuration.dataCapMB = 3;
        break;
    case 3:
        configuration.dataCapMB = 0;
        break;
    default:
        configuration.connection.mountpoint = QStringLiteral("OTHER");
        break;
    }
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    if (allowance < 0) {
        QCOMPARE(manager.connectionStatus(), Status::Error);
        QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
        QCOMPARE(attempts.hosts.size(), 1);
        return;
    }
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(attempts.hosts.size(), 2);
    if (allowance == 0) {
        receive(attempts.latest, 100 * MB);
        QCOMPARE(manager.connectionStatus(), Status::Connected);
    } else {
        receive(attempts.latest, allowance - 1);
        QCOMPARE(manager.connectionStatus(), Status::Connected);
        _receiveToTheLimit(attempts.latest, 1);
        QCOMPARE(manager.connectionStatus(), Status::Error);
    }
    manager.shutdown();
}

void NTRIPDataUsageTest::_dataCapLoweredBelowTheCount()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto configuration = dataCapConfiguration(0);
    initialize(manager, configuration);
    receive(attempts.latest, 2 * MB);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // A limit set below what has arrived ends the connection as it would have.
    configuration.dataCapMB = 1;
    manager.setConfiguration(configuration);
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("stopped at the data limit")));
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    verifyExpectedLogMessage();
    QCOMPARE(manager.connectionStatus(), Status::Error);
    QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
    QCOMPARE(attempts.hosts.size(), 1);
}

void NTRIPDataUsageTest::_dataCapAcrossFailover()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto config = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    config.dataCapMB = 1;
    initialize(manager, config);
    receive(attempts.latest, MB / 2);
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.50 of 1 MB"));
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    _receiveToTheLimit(attempts.latest, MB / 2);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(manager.dataUsage(), QStringLiteral("1.00 of 1 MB"));
    manager.retryNTRIP();
    QCOMPARE(attempts.hosts.last(), config.connection.host);
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.00 of 1 MB"));
}

void NTRIPDataUsageTest::_dataCapStopsSocketReads()
{
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    NTRIPManager manager;
    auto config = dataCapConfiguration(1);
    config.connection = caster.connectionConfig();
    initialize(manager, config);
    auto* connection = caster.waitForConnection();
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest().endsWith("\r\n\r\n"));
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("stopped at the data limit")));
    const QByteArray response = "HTTP/1.1 200 OK\r\n\r\n" + QByteArray(2 * MB, 'x');
    QCOMPARE(connection->write(response), response.size());
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(manager.connectionStats()->messagesReceived(), 0U);
    QVERIFY(manager._linkBytes >= MB);
    QVERIFY(manager._linkBytes < MB + NTRIPHttpSession::READ_CHUNK_BYTES);
}

void NTRIPDataUsageTest::_limitEditedDuringBackoff()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto configuration = dataCapConfiguration(0);
    initialize(manager, configuration);
    receive(attempts.latest, 2 * MB);
    _fail(attempts.latest, QStringLiteral("unreachable"));
    configuration.dataCapMB = 1;
    manager.setConfiguration(configuration);
    configuration.dataCapMB = 10;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(2)));
    QCOMPARE(attempts.hosts.size(), 2);
    QCOMPARE(manager.dataUsage(), QStringLiteral("2.00 of 10 MB"));
}

UT_REGISTER_TEST_LIGHTWEIGHT(NTRIPDataUsageTest, TestLabel::Unit)
