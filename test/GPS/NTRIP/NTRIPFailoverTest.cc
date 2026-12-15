#include "NTRIPFailoverTest.h"

#include <QtTest/QSignalSpy>

#include "Corrections/Support/CorrectionFixture.h"
#include "Protocols/Support/ProtocolTestPackets.h"

using namespace GPSTest;

void NTRIPFailoverTest::_failoverGoesOnAfterThreeFailures_data()
{
    QTest::addColumn<bool>("failover");
    QTest::newRow("on") << true;
    // Saved casters alone change nothing: the entered caster is retried as before.
    QTest::newRow("off") << false;
}

void NTRIPFailoverTest::_failoverGoesOnAfterThreeFailures()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(bool, failover);
    const QString entered = mockCasterConfiguration().connection.host;
    const QString suffix = QStringLiteral(" (saved caster Backup)");
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    configuration.failover = failover;
    initialize(manager, configuration);

    // The delays between attempts are those of a single caster, whichever caster the next attempt goes to.
    for (const int seconds : {1, 2, 4}) {
        QVERIFY(!manager.statusMessage().endsWith(suffix));
        _fail(attempts.latest, QStringLiteral("unreachable"));
        QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
        QVERIFY(manager.statusMessage().contains(QStringLiteral("in %1s: unreachable").arg(seconds)));
        QVERIFY(scheduler.advanceBy(std::chrono::seconds(seconds) - std::chrono::milliseconds(1)));
        QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
        QVERIFY(manager.statusMessage().contains(QStringLiteral("in 1s: unreachable")));
        QCOMPARE(manager.statusMessage().endsWith(suffix), failover && seconds == 4);
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
        QCOMPARE(manager.connectionStatus(), Status::Connecting);
    }
    // Three failed attempts without corrections leave the entered caster for the next saved one.
    const QString fourth = failover ? kBackupHost : entered;
    QCOMPARE(attempts.hosts, (QStringList{entered, entered, entered, fourth}));
    // The status says so for as long as the caster in use is not the one entered.
    QCOMPARE(manager.statusMessage().endsWith(suffix), failover);
    QVERIFY(manager.statusMessage().contains(fourth));
    attempts.latest->simulateRtcmData(GPSTest::rtcmMessage(1005), scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(manager.statusMessage(), failover ? NTRIPManager::tr("Connected") + suffix : NTRIPManager::tr("Connected"));

    // A caster that served is kept: it has three attempts again before the next one is tried.
    _fail(attempts.latest, QStringLiteral("dropped"), NTRIPError::ServerDisconnected);
    QCOMPARE(manager.statusMessage().endsWith(suffix), failover);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(attempts.hosts.last(), fourth);
    manager.shutdown();
}

void NTRIPFailoverTest::_failoverLeavesAWrongLoginToTheUser()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup"))}));
    // What is wrong with the caster that is entered is for the user to see, not to be hidden by another caster.
    _fail(attempts.latest, QStringLiteral("check username and password"), NTRIPError::AuthFailed);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(manager.statusMessage(), QStringLiteral("check username and password"));
    QVERIFY(scheduler.advanceBy(NTRIPFailure::MAX_RETRY_AFTER));
    QCOMPARE(attempts.hosts.size(), 1);
}

void NTRIPFailoverTest::_failoverLeavesOutASavedCasterThatRefuses()
{
    using Status = NTRIPManager::ConnectionStatus;
    const QString entered = mockCasterConfiguration().connection.host;
    const QString third = QStringLiteral("third.example.com");
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup")), savedCaster(QStringLiteral("Third"), third)});
    configuration.requireVehicle = true;
    manager.setVehicleConnected(true);
    initialize(manager, configuration);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), kBackupHost);

    // A saved caster that refuses the login would refuse it again: the next one is tried, and the connection goes
    // on instead of ending with an error about a caster that is not the one entered.
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:")));
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("Leaving out saved caster \"Backup\"")));
    attempts.latest->simulateError(NTRIPError::AuthFailed, QStringLiteral("check username and password"));
    deliverQueuedCalls();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QVERIFY(manager.statusMessage().endsWith(QStringLiteral("check username and password (saved caster Third)")));
    QVERIFY(advanceToReconnect(manager, scheduler));
    QCOMPARE(attempts.hosts.last(), third);

    // After the last saved caster comes the entered one again, and then the saved casters without the one left out.
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), entered);
    QVERIFY(!manager.statusMessage().contains(QStringLiteral("saved caster")));
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), third);
    QVERIFY(manager.failoverIssues().first().contains(QStringLiteral("rejected")));
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VEHICLE_HOLD));
    manager.setVehicleConnected(true);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), third);
    QVERIFY(manager.failoverIssues().first().contains(QStringLiteral("rejected")));
    auto updated = manager.configuration();
    updated.savedCasters.first().connection.password = QStringLiteral("new");
    manager.setConfiguration(updated);
    QVERIFY(manager.failoverIssues().first().isEmpty());
    QCOMPARE(attempts.hosts.count(kBackupHost), 1);
    manager.shutdown();
}

void NTRIPFailoverTest::_failoverTakesOnlyCastersItCanUse_data()
{
    QTest::addColumn<NTRIPManager::SavedCaster>("caster");
    QTest::addColumn<bool>("used");
    const auto changed = [](auto change) {
        NTRIPManager::SavedCaster caster = savedCaster(QStringLiteral("Backup"));
        change(caster.connection);
        return caster;
    };
    QTest::newRow("another-host") << changed([](NTRIPConnectionConfig&) {}) << true;
    // The caster that is entered, saved: only its trusted certificate may differ.
    QTest::newRow("the-entered-caster") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = mockCasterConfiguration().connection.host;
        connection.pinnedCertificate = QStringLiteral("caster.example.com:2101|") + QString(64, u'a');
    }) << false;
    QTest::newRow("another-mountpoint-of-the-entered-caster") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = mockCasterConfiguration().connection.host;
        connection.mountpoint = QStringLiteral("OTHER");
    }) << true;
    QTest::newRow("no-mountpoint") << changed([](NTRIPConnectionConfig& connection) { connection.mountpoint.clear(); }) << false;
    // A self-signed certificate is accepted only against the one trusted before.
    QTest::newRow("self-signed-never-trusted") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
    }) << false;
    QTest::newRow("self-signed-other-endpoint") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = QStringLiteral("example.net:2101|") + QString(64, u'a');
    }) << false;
    QTest::newRow("self-signed-missing-digest") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.endpoint() + QLatin1Char('|');
    }) << false;
    QTest::newRow("self-signed-non-hex") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.endpoint() + QLatin1Char('|') + QString(64, u'z');
    }) << false;
    QTest::newRow("self-signed-ipv6") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = QStringLiteral("fe80::1%2");
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = QStringLiteral("[fe80::1%2]:2101|") + QString(64, u'a');
    }) << true;
    QTest::newRow("self-signed-trusted") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.host + QLatin1Char(':') + QString::number(connection.port) + QLatin1Char('|') + QString(64, u'a');
    }) << true;
}

void NTRIPFailoverTest::_failoverTakesOnlyCastersItCanUse()
{
    QFETCH(NTRIPManager::SavedCaster, caster);
    QFETCH(bool, used);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    const auto configuration = failoverConfiguration({caster});
    initialize(manager, configuration);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(manager.failoverIssues().size(), 1);
    QCOMPARE(manager.failoverIssues().first().isEmpty(), used);
    QCOMPARE(attempts.connections.size(), 4);
    QCOMPARE(attempts.connections.last(), used ? caster.connection : configuration.connection);
    QCOMPARE(manager.statusMessage().endsWith(QStringLiteral("(saved caster Backup)")), used);
    manager.shutdown();
}

void NTRIPFailoverTest::_equivalentCasterAddresses_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("alias");
    QTest::addColumn<bool>("equivalent");
    QTest::newRow("ipv6") << QStringLiteral("::1") << QStringLiteral("[::1]") << true;
    QTest::newRow("dns") << QStringLiteral("caster.example.com") << QStringLiteral("CASTER.example.com") << true;
    QTest::newRow("scope") << QStringLiteral("fe80::1%2") << QStringLiteral("[fe80::1%3]") << false;
}

void NTRIPFailoverTest::_equivalentCasterAddresses()
{
    QFETCH(QString, host);
    QFETCH(QString, alias);
    QFETCH(bool, equivalent);
    const auto backup = savedCaster(QStringLiteral("Backup"), alias);
    auto account = backup;
    account.connection.username = QStringLiteral("other");
    auto mount = backup;
    mount.connection.mountpoint = QStringLiteral("OTHER");
    auto tls = backup;
    tls.connection.useTls = true;
    auto config = failoverConfiguration({backup, account, mount, tls});
    config.connection.host = host;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    initialize(manager, config);
    const auto issues = manager.failoverIssues();
    QCOMPARE(issues.size(), 4);
    QCOMPARE(!issues.first().isEmpty(), equivalent);
    for (const auto& issue : issues.sliced(1)) {
        QVERIFY(issue.isEmpty());
    }
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.connections.last(), equivalent ? account.connection : backup.connection);
}

void NTRIPFailoverTest::_duplicateBackupsShareRejections()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    const auto first = savedCaster(QStringLiteral("First"));
    auto alias = savedCaster(QStringLiteral("Alias"), kBackupHost.toUpper());
    auto other = first;
    other.name = QStringLiteral("Other account");
    other.connection.username = QStringLiteral("other");
    auto config = failoverConfiguration({first, alias, other});
    initialize(manager, config);
    QVERIFY(manager.failoverIssues().at(0).isEmpty());
    QVERIFY(manager.failoverIssues().at(1).contains(QStringLiteral("duplicates")));
    QVERIFY(manager.failoverIssues().at(2).isEmpty());
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.connections.last(), first.connection);
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:")));
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("Leaving out saved caster")));
    attempts.latest->simulateError(NTRIPError::AuthFailed, QStringLiteral("bad login"));
    deliverQueuedCalls();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(8)));
    QCOMPARE(attempts.connections.last(), other.connection);
    config.savedCasters.removeFirst();
    manager.setConfiguration(config);
    QVERIFY(manager.failoverIssues().first().contains(QStringLiteral("rejected")));
    config.savedCasters.first().connection.password = QStringLiteral("changed");
    manager.setConfiguration(config);
    QVERIFY(manager.failoverIssues().first().isEmpty());
}

void NTRIPFailoverTest::_failoverDropsAnotherCastersRetryAfter_data()
{
    QTest::addColumn<int>("priorFailures");
    QTest::newRow("first-failure") << 0;
    QTest::newRow("second-failure") << 1;
    QTest::newRow("third-failure") << 2;
}

void NTRIPFailoverTest::_failoverDropsAnotherCastersRetryAfter()
{
    using namespace std::chrono_literals;
    QFETCH(int, priorFailures);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup"))}));
    QVERIFY(_failAttempts(manager, scheduler, attempts, priorFailures));
    const auto backoff = std::chrono::seconds(1 << priorFailures);
    // The entered caster asks to be left alone for five minutes, which says nothing of the next caster.
    _fail(attempts.latest, QStringLiteral("busy"), NTRIPError::HttpError, std::chrono::seconds(300));
    QVERIFY(scheduler.advanceBy(backoff - 1ms));
    QCOMPARE(attempts.hosts.size(), priorFailures + 1);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    // Both are busy. The primary becomes available first.
    _fail(attempts.latest, QStringLiteral("busy too"), NTRIPError::HttpError, std::chrono::seconds(300));
    QVERIFY(scheduler.advanceBy(300s - backoff - 1ms));
    QCOMPARE(attempts.hosts.size(), priorFailures + 2);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(attempts.hosts.last(), mockCasterConfiguration().connection.host);
    QVERIFY(!manager.failoverIssues().first().isEmpty());
    manager.shutdown();
}

void NTRIPFailoverTest::_retryAfterSurvivesFailover()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    auto alias = savedCaster(QStringLiteral("Other stream"), mockCasterConfiguration().connection.host);
    alias.connection.mountpoint = QStringLiteral("OTHER");
    alias.connection.username = QStringLiteral("other");
    initialize(manager, failoverConfiguration({alias, savedCaster(QStringLiteral("Backup"))}));
    QVERIFY(_failAttempts(manager, scheduler, attempts, 2));
    QSignalSpy issues(&manager, &NTRIPManager::failoverIssuesChanged);
    _fail(attempts.latest, QStringLiteral("busy"), NTRIPError::HttpError, 300s);
    QCOMPARE(issues.size(), 1);
    QVERIFY(manager.failoverIssues().first().contains(QStringLiteral("wait")));
    QVERIFY(manager.failoverIssues().last().isEmpty());
    QVERIFY(scheduler.advanceBy(4s));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    _fail(attempts.latest, QStringLiteral("offline"));
    QVERIFY(scheduler.advanceBy(8s));
    _fail(attempts.latest, QStringLiteral("offline"));
    QVERIFY(scheduler.advanceBy(16s));
    // Both endpoints are busy. The primary becomes available first, 28 seconds into its original delay.
    _fail(attempts.latest, QStringLiteral("also busy"), NTRIPError::HttpError, 300s);
    QVERIFY(!manager.failoverIssues().last().isEmpty());
    QVERIFY(scheduler.advanceBy(272s - 1ms));
    QCOMPARE(attempts.hosts.size(), 6);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(attempts.hosts.size(), 7);
    QCOMPARE(attempts.hosts.last(), alias.connection.host);
    QCOMPARE(manager.streamMountpoint(), mockCasterConfiguration().connection.mountpoint);
    QVERIFY(manager.failoverIssues().first().isEmpty());
    QVERIFY(!manager.failoverIssues().last().isEmpty());
    QVERIFY(scheduler.advanceBy(28s));
    QVERIFY(manager.failoverIssues().last().isEmpty());
    QCOMPARE(issues.size(), 4);
}

void NTRIPFailoverTest::_retryAfterSurvivesResuming_data()
{
    QTest::addColumn<bool>("vehicle");
    QTest::newRow("network-returns") << false;
    QTest::newRow("vehicle-returns") << true;
}

void NTRIPFailoverTest::_retryAfterSurvivesResuming()
{
    using namespace std::chrono_literals;
    QFETCH(bool, vehicle);
    ManualScheduler scheduler;
    FakeNetworkMonitor network(true);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    NTRIPAttempts attempts(manager);
    manager.setVehicleConnected(true);
    initialize(manager, vehicleGateConfiguration());
    if (vehicle) {
        manager.setVehicleConnected(false);
    } else {
        network.setHasNetwork(false);
    }
    _fail(attempts.latest, QStringLiteral("busy"), NTRIPError::HttpError, 60s);
    QVERIFY(scheduler.advanceBy(5s));
    manager.setVehicleConnected(true);
    network.setHasNetwork(true);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(scheduler.advanceBy(55s - 1ms));
    QCOMPARE(attempts.hosts.size(), 1);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(attempts.hosts.size(), 2);
}

void NTRIPFailoverTest::_unrelatedChangesKeepBackup()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto config = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, config);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 2));
    _fail(attempts.latest, QStringLiteral("offline"));
    config.savedCasters.prepend(savedCaster(QStringLiteral("Third"), QStringLiteral("third.example.com")));
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(4s - 1ms));
    QCOMPARE(attempts.hosts.size(), 3);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    const auto active = attempts.latest;
    config.savedCasters.first().connection.mountpoint = QStringLiteral("UPDATED");
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    config.savedCasters.move(0, 1);
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    config.savedCasters.removeLast();
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(attempts.hosts.size(), 4);
    QCOMPARE(attempts.latest, active);
    QCOMPARE(active->stopCount, 0);
}

void NTRIPFailoverTest::_failoverStartsAgainFromTheEnteredCaster_data()
{
    QTest::addColumn<int>("action");
    QTest::newRow("disconnect-and-connect") << 0;
    QTest::newRow("active-backup-removed") << 1;
    QTest::newRow("active-backup-edited") << 4;
    QTest::newRow("failover-turned-off") << 2;
    QTest::newRow("mountpoint-change") << 3;
}

void NTRIPFailoverTest::_failoverStartsAgainFromTheEnteredCaster()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(int, action);
    const QString entered = mockCasterConfiguration().connection.host;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager, true);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, configuration);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // While the entered caster is in use, the saved casters can change without a word to the stream.
    configuration.savedCasters.append(savedCaster(QStringLiteral("Third"), QStringLiteral("third.example.com")));
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(attempts.hosts, QStringList{entered});

    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QVERIFY(manager.statusMessage().endsWith(QStringLiteral("(saved caster Backup)")));
    // The certificate setting is the entered caster's: nothing a saved caster's connection reports is stored in it.
    QSignalSpy pins(&manager, &NTRIPManager::certificatePinChanged);
    emit attempts.latest->certificatePinned(QStringLiteral("backup.example.com:2101|") + QString(64, u'b'));
    QVERIFY(pins.isEmpty());
    QVERIFY(manager.configuration().connection.pinnedCertificate.isEmpty());

    const qsizetype before = attempts.hosts.size();
    switch (action) {
    case 0:
        configuration.enabled = false;
        manager.setConfiguration(configuration);
        QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
        QCOMPARE(manager.statusMessage(), NTRIPManager::tr("Disconnected"));
        configuration.enabled = true;
        break;
    case 1:
        configuration.savedCasters.removeFirst();
        break;
    case 2:
        configuration.failover = false;
        break;
    case 4:
        configuration.savedCasters.first().connection.password = QStringLiteral("new");
        break;
    default:
        configuration.connection.mountpoint = QStringLiteral("OTHER");
        break;
    }
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(attempts.hosts.size(), before + 1);
    QCOMPARE(attempts.hosts.last(), entered);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QVERIFY(!manager.statusMessage().contains(QStringLiteral("saved caster")));
    manager.shutdown();
}

void NTRIPFailoverTest::_correctionLossDuringFailover()
{
    CorrectionFixture fixture(std::nullopt);
    fixture.links.first().vehicles = {{1, true}};
    NTRIPManager manager(nullptr, &fixture.scheduler, {.corrections = &fixture.corrections});
    NTRIPAttempts attempts(manager, true);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup"))}));
    const auto frame = rtcmMsmFrame(1077, 9);
    attempts.latest->simulateRtcmData(frame, fixture.scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(fixture.corrections.completeFrames(), 1ULL);

    for (int delay : {1, 2, 4}) {
        _fail(attempts.latest, QStringLiteral("unreachable"));
        QVERIFY(fixture.scheduler.advanceBy(std::chrono::seconds(delay)));
    }
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown.size(), 1);
    attempts.latest->simulateRtcmData(frame, fixture.scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
    QCOMPARE(fixture.corrections.selectedStream().instanceId, QStringLiteral("ntrip://backup.example.com:2101/TEST"));
}

void NTRIPFailoverTest::_removedBackupCannotStartDuringDebounce()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, configuration);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 2));
    _fail(attempts.latest, QStringLiteral("unreachable"));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(4) - std::chrono::milliseconds(1)));
    configuration.savedCasters.clear();
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(attempts.hosts.size(), 4);
    QVERIFY(!attempts.hosts.contains(kBackupHost));
}

void NTRIPFailoverTest::_removedBackupCannotFinishHandshake()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPAttempts attempts(manager);
    auto config = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, config);
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    const auto removed = attempts.latest;
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    config.savedCasters.clear();
    manager.setConfiguration(config);
    QVERIFY(!removed || removed->stopCount == 1);
    if (removed) {
        removed->simulateRtcmData(GPSTest::rtcmMessage(1005), scheduler.nowMs());
        deliverQueuedCalls();
    }
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    QCOMPARE(manager.connectionStats()->messagesReceived(), 0U);
    QCOMPARE(attempts.hosts.last(), config.connection.host);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(attempts.hosts.size(), 5);
}

UT_REGISTER_TEST_LIGHTWEIGHT(NTRIPFailoverTest, TestLabel::Unit)
