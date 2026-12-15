#include "NTRIPManagerTest.h"

#include <limits>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Corrections/Support/CorrectionFixture.h"
#include "GPSCorrectionManager.h"
#include "ManualScheduler.h"
#include "NMEASentence.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIP/Support/NTRIPTestHelpers.h"
#include "NTRIP/Support/ScriptedNTRIPCaster.h"
#include "NTRIPHttpSession.h"
#include "NTRIPManager.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCNetworkAvailabilityMonitor.h"
#include "RTCMFramer.h"
#include "Support/GPSTestHelpers.h"

using namespace GPSTest;

namespace {

constexpr std::chrono::milliseconds SettingsDebounce{250};

void initialize(NTRIPManager& manager, const NTRIPManager::Configuration& configuration = mockCasterConfiguration())
{
    manager.setConfiguration(configuration);
    manager.init();
}

/// The casters a manager's connection attempts go to, in order, each attempt a mock transport.
class Attempts
{
public:
    explicit Attempts(NTRIPManager& manager, bool autoConnect = false)
    {
        manager.setTransportFactory([this, autoConnect](const NTRIPManager::Configuration& configuration, QObject* parent) {
            hosts.append(configuration.connection.host);
            latest = new MockNTRIPTransport(parent);
            latest->autoConnect = autoConnect;
            return latest;
        });
    }

    QStringList hosts;
    QPointer<MockNTRIPTransport> latest;
};

const QString kBackupHost = QStringLiteral("backup.example.com");

/// A saved caster at @a host, which differs from mockCasterConfiguration()'s.
NTRIPManager::SavedCaster savedCaster(const QString& name, const QString& host = kBackupHost)
{
    NTRIPManager::SavedCaster caster;
    caster.name = name;
    caster.connection = mockCasterConfiguration().connection;
    caster.connection.host = host;
    return caster;
}

/// mockCasterConfiguration() with @a casters saved and failover on.
NTRIPManager::Configuration failoverConfiguration(const QList<NTRIPManager::SavedCaster>& casters)
{
    NTRIPManager::Configuration configuration = mockCasterConfiguration();
    configuration.failover = true;
    configuration.savedCasters = casters;
    return configuration;
}

const QString kWaitingForVehicle = QStringLiteral("Waiting for a vehicle");
constexpr std::chrono::seconds VehicleHold{10};

/// mockCasterConfiguration() for a connection that runs only while a vehicle is connected.
NTRIPManager::Configuration vehicleGateConfiguration()
{
    NTRIPManager::Configuration configuration = mockCasterConfiguration();
    configuration.requireVehicle = true;
    return configuration;
}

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

class FakeNetworkMonitor : public QGCNetworkAvailabilityMonitor
{
public:
    explicit FakeNetworkMonitor(bool hasNetwork)
        : QGCNetworkAvailabilityMonitor(hasNetwork, nullptr)
    {}

    void setHasNetwork(bool hasNetwork) { _setAvailable(hasNetwork); }
};

}  // namespace

void NTRIPManagerTest::_fail(MockNTRIPTransport* transport, const QString& detail, NTRIPError code, std::chrono::milliseconds retryAfter)
{
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*") + QRegularExpression::escape(detail)));
    transport->simulateError(code, detail, retryAfter);
    deliverQueuedCalls();
    verifyExpectedLogMessage();
}

void NTRIPManagerTest::_stopFromIdleIsNoop()
{
    NTRIPManager manager;
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QCOMPARE(manager.connectionStatusText(), NTRIPManager::tr("Disconnected"));
    QCOMPARE(manager.property("connectionStatusText").toString(), NTRIPManager::tr("Disconnected"));
    manager._stop();
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
}

void NTRIPManagerTest::_transportFactory()
{
    NTRIPManager manager;
    QList<QObject*> parents;
    QString requestedHost;
    MockNTRIPTransport* transport = nullptr;
    manager.setTransportFactory([&](const NTRIPManager::Configuration& configuration, QObject* parent) {
        parents.append(parent);
        requestedHost = configuration.connection.host;
        transport = new MockNTRIPTransport(parent);
        return transport;
    });
    initialize(manager);
    QCOMPARE(parents.size(), 1);
    QCOMPARE(parents.first(), &manager);
    QCOMPARE(requestedHost, mockCasterConfiguration().connection.host);
    QVERIFY(transport);
    QCOMPARE(transport->startCount, 1);
}

void NTRIPManagerTest::_stopCancelsDeferredSettings_data()
{
    QTest::addColumn<bool>("shutdown");
    QTest::newRow("restartable-stop") << false;
    QTest::newRow("permanent-shutdown") << true;
}

void NTRIPManagerTest::_stopCancelsDeferredSettings()
{
    QFETCH(bool, shutdown);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto* first = injectMockTransport(manager, true);
    initialize(manager);
    QCOMPARE(first->startCount, 1);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    auto changed = manager.configuration();
    changed.connection.mountpoint = QStringLiteral("CHANGED");
    manager.setConfiguration(changed);
    auto* replacement = injectMockTransport(manager, true);
    if (shutdown) {
        manager.shutdown();
    } else {
        manager._stop();
    }
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(replacement->startCount, 0);
    if (shutdown) {
        changed.connection.mountpoint = QStringLiteral("AFTER_SHUTDOWN");
        manager.setConfiguration(changed);
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
        QCOMPARE(replacement->startCount, 0);
    }
    manager._start();
    QCOMPARE(replacement->startCount, shutdown ? 0 : 1);
}

void NTRIPManagerTest::_newSessionRetryBudget_data()
{
    QTest::addColumn<int>("action");
    QTest::newRow("stop-start") << 0;
    QTest::newRow("disable-enable") << 1;
    QTest::newRow("automatic-reconnect") << 2;
    QTest::newRow("qml-retry-enables-connection") << 3;
}

void NTRIPManagerTest::_newSessionRetryBudget()
{
    QFETCH(int, action);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto* transport = injectMockTransport(manager);
    manager.setConfiguration(mockCasterConfiguration());
    manager.init();

    const auto failWithExpectedDelay = [&](std::chrono::milliseconds expectedDelay) {
        _fail(transport, QStringLiteral("retry budget"));
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
        QVERIFY(manager.statusMessage().contains(QStringLiteral("in %1s").arg(expectedDelay.count() / 1000)));
        transport = injectMockTransport(manager);
        if (expectedDelay > std::chrono::milliseconds(1)) {
            QVERIFY(scheduler.advanceBy(expectedDelay - std::chrono::milliseconds(1)));
            QCOMPARE(transport->startCount, 0);
        }
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
        QCOMPARE(transport->startCount, 1);
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    };

    // Spend part of the budget; only an automatic reconnect keeps backing off from here.
    failWithExpectedDelay(std::chrono::seconds(1));
    failWithExpectedDelay(std::chrono::seconds(2));
    if (action == 0) {
        manager._stop();
        transport = injectMockTransport(manager);
        manager._start();
    } else if (action == 1) {
        manager.setConfiguration(mockCasterConfiguration(false));
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
        transport = injectMockTransport(manager);
        manager.setConfiguration(mockCasterConfiguration(true));
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
    } else if (action == 2) {
        failWithExpectedDelay(std::chrono::seconds(4));
    } else {
        _fail(transport, QStringLiteral("authentication"), NTRIPError::AuthFailed);
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
        manager.setConfiguration(mockCasterConfiguration(false));
        transport = injectMockTransport(manager);
        QVERIFY(manager.metaObject()->indexOfMethod("retryNTRIP()") >= 0);
        QSignalSpy enableRequested(&manager, &NTRIPManager::enableRequested);
        manager.retryNTRIP();
        QCOMPARE(enableRequested.count(), 1);
    }
    QCOMPARE(transport->startCount, 1);
    QVERIFY(manager.configuration().enabled);
    const auto expectedDelay = action == 2 ? std::chrono::seconds(8) : std::chrono::seconds(1);
    _fail(transport, QStringLiteral("retry budget"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(manager.statusMessage().contains(QStringLiteral("in %1s").arg(expectedDelay.count())));
    auto* retry = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(expectedDelay - std::chrono::milliseconds(1)));
    QCOMPARE(retry->startCount, 0);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(retry->startCount, 1);
}

void NTRIPManagerTest::_statusCallbackStopsTransition()
{
    NTRIPManager manager;
    manager.setConfiguration(mockCasterConfiguration());
    auto* transport = injectMockTransport(manager);
    QList<NTRIPManager::ConnectionStatus> observed;
    connect(&manager, &NTRIPManager::connectionStatusChanged, this, [&]() {
        observed.append(manager.connectionStatus());
        if (manager.connectionStatus() == NTRIPManager::ConnectionStatus::Connecting) {
            manager._stop();
        }
    });
    manager._start();
    // Observers see the settled state after the transport has started, never a half-entered state.
    QCOMPARE(observed, (QList<NTRIPManager::ConnectionStatus>{NTRIPManager::ConnectionStatus::Connecting, NTRIPManager::ConnectionStatus::Disconnected}));
    QCOMPARE(transport->startCount, 1);
    QCOMPARE(transport->stopCount, 1);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
}

void NTRIPManagerTest::_connectedCallbackStopsTransition()
{
    NTRIPManager manager;
    auto* transport = injectMockTransport(manager);
    initialize(manager);
    connect(&manager, &NTRIPManager::connectionStatusChanged, this, [&]() {
        if (manager.connectionStatus() == NTRIPManager::ConnectionStatus::Connected) {
            manager._stop();
        }
    });
    transport->simulateConnect();
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QCOMPARE(transport->stopCount, 1);
    QVERIFY(manager.ggaSource().isEmpty());
}

void NTRIPManagerTest::_plaintextCredentialWarningIsVisibleState_data()
{
    QTest::addColumn<bool>("tls");
    QTest::newRow("plaintext") << false;
    QTest::newRow("tls") << true;
}

void NTRIPManagerTest::_plaintextCredentialWarningIsVisibleState()
{
    QFETCH(bool, tls);
    NTRIPManager mgr;
    auto configuration = mockCasterConfiguration();
    configuration.connection.username = QStringLiteral("user");
    configuration.connection.useTls = tls;
    auto* transport = injectMockTransport(mgr);
    initialize(mgr, configuration);
    QSignalSpy warningSpy(&mgr, &NTRIPManager::securityWarningChanged);

    // Only a stream that is sending its credentials in the clear warns.
    QVERIFY(mgr.securityWarning().isEmpty());
    transport->simulateConnect();
    QCOMPARE(warningSpy.count(), tls ? 0 : 1);
    QCOMPARE(mgr.securityWarning().contains(QStringLiteral("without TLS")), !tls);

    mgr._stop();
    QCOMPARE(warningSpy.count(), tls ? 0 : 2);
    QVERIFY(mgr.securityWarning().isEmpty());
}

void NTRIPManagerTest::_certificatePinWriteBackKeepsConnection()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto configuration = mockCasterConfiguration();
    configuration.connection.useTls = true;
    configuration.connection.allowSelfSignedCerts = true;
    auto* transport = injectMockTransport(manager, true);
    initialize(manager, configuration);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    auto* replacement = injectMockTransport(manager, true);
    QSignalSpy pins(&manager, &NTRIPManager::certificatePinChanged);

    const QString pin = QStringLiteral("caster.example.com:2101|") + QString(64, QLatin1Char('a'));
    emit transport->certificatePinned(pin);
    QCOMPARE(pins.size(), 1);
    QCOMPARE(pins.first().first().toString(), pin);

    // The settings store the pin and apply it back; the connection that trusted the certificate stays up.
    configuration.connection.pinnedCertificate = pin;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(pins.size(), 1);
    QCOMPARE(transport->stopCount, 0);
    QCOMPARE(replacement->startCount, 0);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    manager._stop();
}

void NTRIPManagerTest::_optingOutForgetsCertificatePin_data()
{
    QTest::addColumn<bool>("allowSelfSigned");
    QTest::newRow("opted-in-keeps-pin") << true;
    QTest::newRow("opted-out-forgets-pin") << false;
}

void NTRIPManagerTest::_optingOutForgetsCertificatePin()
{
    QFETCH(bool, allowSelfSigned);
    NTRIPManager manager;
    QSignalSpy pins(&manager, &NTRIPManager::certificatePinChanged);
    auto configuration = mockCasterConfiguration(false);
    configuration.connection.allowSelfSignedCerts = allowSelfSigned;
    configuration.connection.pinnedCertificate = QStringLiteral("caster.example.com:2101|") + QString(64, QLatin1Char('a'));
    manager.setConfiguration(configuration);
    QCOMPARE(pins.size(), allowSelfSigned ? 0 : 1);
    if (!allowSelfSigned) {
        QVERIFY(pins.first().first().toString().isEmpty());
    }
    QCOMPARE(manager.configuration().connection.pinnedCertificate.isEmpty(), !allowSelfSigned);
}

// ---------------------------------------------------------------------------
// Reconnect backoff (migrated from NTRIPReconnectPolicyTest)
// ---------------------------------------------------------------------------

void NTRIPManagerTest::_reconnectGivesUpAfterAttemptCeiling()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto* transport = injectMockTransport(manager);
    initialize(manager);

    constexpr int ATTEMPTS = 100;
    for (int attempt = 1; attempt <= ATTEMPTS; ++attempt) {
        _fail(transport, QStringLiteral("refused"));
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
        transport = injectMockTransport(manager);
        QVERIFY(scheduler.advanceBy(std::chrono::seconds(30)));
        QCOMPARE(transport->startCount, 1);
    }
    _fail(transport, QStringLiteral("last refusal"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(manager.statusMessage(), QStringLiteral("Gave up after %1 reconnect attempts: last refusal").arg(ATTEMPTS));
}

void NTRIPManagerTest::_reconnectCancelStopsTimer()
{
    ManualScheduler scheduler;
    NTRIPManager mgr(nullptr, &scheduler);
    auto* transport = injectMockTransport(mgr);
    initialize(mgr);
    _fail(transport, QStringLiteral("cancel"));
    auto* retry = injectMockTransport(mgr);
    mgr._stop();
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(retry->startCount, 0);
}

void NTRIPManagerTest::_reconnectBackoffResetsOnCorrections()
{
    ManualScheduler scheduler;
    NTRIPManager mgr(nullptr, &scheduler);
    auto* transport = injectMockTransport(mgr, true);
    initialize(mgr);
    const auto dropAfterHandshake = [&](int expectedSeconds) {
        QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
        _fail(transport, QStringLiteral("caster closed"), NTRIPError::ServerDisconnected);
        QVERIFY(mgr.statusMessage().contains(QStringLiteral("%1s").arg(expectedSeconds)));
        transport = injectMockTransport(mgr, true);
        QVERIFY(scheduler.advanceBy(std::chrono::seconds(expectedSeconds)));
        QCOMPARE(transport->startCount, 1);
    };

    // A caster that accepts each request and then drops it keeps backing off.
    for (const int seconds : {1, 2, 4}) {
        dropAfterHandshake(seconds);
    }
    transport->simulateRtcmData(GPSTest::rtcmMessage(1005), scheduler.nowMs());
    deliverQueuedCalls();
    dropAfterHandshake(1);
}

void NTRIPManagerTest::_correctionLossDuringRetry()
{
    CorrectionFixture fixture(std::nullopt);
    fixture.links.first().vehicles = {{1, true}};
    NTRIPManager manager(nullptr, &fixture.scheduler, {.corrections = &fixture.corrections});
    auto* transport = injectMockTransport(manager, true);
    initialize(manager);
    const auto frame = rtcmMsmFrame(1077, 9);
    transport->simulateRtcmData(frame, fixture.scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(fixture.corrections.completeFrames(), 1ULL);
    _fail(transport, QStringLiteral("caster closed"), NTRIPError::ServerDisconnected);
    auto* retry = injectMockTransport(manager, true);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(retry->startCount, 1);
    QCOMPARE(fixture.shown.size(), 1);

    retry->simulateRtcmData(frame, fixture.scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 2);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
    manager._stop();
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown.size(), 1);
    QCOMPARE(fixture.spoken.size(), 2);
}

void NTRIPManagerTest::_reconnectWaitsForNetworkAtFailure()
{
    ManualScheduler scheduler;
    FakeNetworkMonitor network(false);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    auto* transport = injectMockTransport(manager);
    initialize(manager);
    QCOMPARE(transport->startCount, 1);

    constexpr int OfflineFailures = 105;
    for (int i = 0; i < OfflineFailures; ++i) {
        _fail(transport, QStringLiteral("offline"));
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
        QCOMPARE(manager.statusMessage(), QStringLiteral("Waiting for network"));
        auto* blockedRetry = injectMockTransport(manager);
        QVERIFY(scheduler.advanceBy(std::chrono::minutes(5)));
        QCOMPARE(blockedRetry->startCount, 0);
        network.setHasNetwork(true);
        QCOMPARE(blockedRetry->startCount, 1);
        QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
        network.setHasNetwork(false);
        transport = blockedRetry;
    }

    network.setHasNetwork(true);
    _fail(transport, QStringLiteral("retry budget"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(manager.statusMessage().contains(QStringLiteral("1s")));
    auto* retry = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(999)));
    QCOMPARE(retry->startCount, 0);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(retry->startCount, 1);
}

void NTRIPManagerTest::_reconnectWaitsWhenNetworkLostDuringBackoff()
{
    ManualScheduler scheduler;
    FakeNetworkMonitor network(true);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    auto* transport = injectMockTransport(manager);
    initialize(manager);
    _fail(transport, QStringLiteral("backoff"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    auto* retry = injectMockTransport(manager);
    network.setHasNetwork(false);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(retry->startCount, 0);
    QCOMPARE(manager.statusMessage(), QStringLiteral("Waiting for network"));
    network.setHasNetwork(true);
    QCOMPARE(retry->startCount, 1);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    _fail(retry, QStringLiteral("after wait"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(manager.statusMessage().contains(QStringLiteral("1s")));
}

void NTRIPManagerTest::_loopbackCasterBypassesNetworkGate_data()
{
    QTest::addColumn<QString>("host");
    QTest::newRow("localhost") << QStringLiteral("localhost");
    QTest::newRow("ipv4-loopback") << QStringLiteral("127.1.2.3");
    QTest::newRow("ipv6-loopback") << QStringLiteral("::1");
}

void NTRIPManagerTest::_loopbackCasterBypassesNetworkGate()
{
    QFETCH(QString, host);
    ManualScheduler scheduler;
    FakeNetworkMonitor network(false);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    auto configuration = mockCasterConfiguration();
    configuration.connection.host = host;
    auto* transport = injectMockTransport(manager);
    initialize(manager, configuration);
    _fail(transport, QStringLiteral("loopback"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(!manager.statusMessage().contains(QStringLiteral("Waiting for network")));
    auto* retry = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(retry->startCount, 1);
}

void NTRIPManagerTest::_waitingStatusObserverCanStopManager()
{
    ManualScheduler scheduler;
    FakeNetworkMonitor network(false);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    auto* transport = injectMockTransport(manager);
    initialize(manager);
    bool stoppedFromStatus = false;
    connect(&manager, &NTRIPManager::statusMessageChanged, this, [&]() {
        if (manager.statusMessage() == QStringLiteral("Waiting for network")) {
            stoppedFromStatus = true;
            manager._stop();
        }
    });

    _fail(transport, QStringLiteral("observer"));
    QVERIFY(stoppedFromStatus);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    auto* retry = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(retry->startCount, 0);
}

void NTRIPManagerTest::_duplicateTransportErrorsScheduleOneRetry()
{
    ManualScheduler scheduler;
    NTRIPManager mgr(nullptr, &scheduler);
    auto* transport = injectMockTransport(mgr);
    initialize(mgr);
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*first failure")));
    transport->simulateError(NTRIPError::SocketError, QStringLiteral("first failure"));
    transport->simulateError(NTRIPError::ServerDisconnected, QStringLiteral("duplicate failure"));
    deliverQueuedCalls();
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(mgr.statusMessage().contains(QStringLiteral("first failure")));
    QVERIFY(!mgr.statusMessage().contains(QStringLiteral("duplicate failure")));
    verifyExpectedLogMessage();
    auto* retry = injectMockTransport(mgr);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(retry->startCount, 1);
}

void NTRIPManagerTest::_retiredTransportErrorCannotAffectNewSession()
{
    ManualScheduler scheduler;
    NTRIPManager mgr(nullptr, &scheduler);
    auto* first = injectMockTransport(mgr);
    initialize(mgr);
    first->simulateError(NTRIPError::HttpError, QStringLiteral("retired failure"), std::chrono::seconds{300});
    mgr._stop();
    auto* second = injectMockTransport(mgr);
    mgr._start();
    deliverQueuedCalls();
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    QCOMPARE(second->startCount, 1);
    auto* unexpected = injectMockTransport(mgr);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(300)));
    QCOMPARE(unexpected->startCount, 0);
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
}

void NTRIPManagerTest::_retryPolicy_data()
{
    QTest::addColumn<qint64>("retryAfterMs");
    QTest::addColumn<int>("attempts");
    QTest::addColumn<bool>("enabled");
    QTest::addColumn<NTRIPError>("code");
    QTest::addColumn<int>("expectedDelayMs");
    QTest::newRow("initial-backoff") << qint64(0) << 0 << true << NTRIPError::HttpError << 1000;
    QTest::newRow("exponential-backoff") << qint64(0) << 4 << true << NTRIPError::HttpError << 16000;
    QTest::newRow("backoff-cap") << qint64(0) << 6 << true << NTRIPError::HttpError << 30000;
    QTest::newRow("hint") << qint64(17000) << 0 << true << NTRIPError::HttpError << 17000;
    QTest::newRow("backoff-dominates") << qint64(1000) << 4 << true << NTRIPError::HttpError << 16000;
    QTest::newRow("negative-hint") << qint64(-1) << 0 << true << NTRIPError::HttpError << 1000;
    QTest::newRow("cap") << std::numeric_limits<qint64>::max() << 0 << true << NTRIPError::HttpError << 300000;
    QTest::newRow("disabled") << qint64(0) << 0 << false << NTRIPError::HttpError << 0;
    QTest::newRow("disabled-with-hint") << qint64(17000) << 0 << false << NTRIPError::HttpError << 0;
    QTest::newRow("authentication") << qint64(0) << 0 << true << NTRIPError::AuthFailed << 0;
    QTest::newRow("authentication-with-hint") << qint64(17000) << 0 << true << NTRIPError::AuthFailed << 0;
    QTest::newRow("invalid-config") << qint64(0) << 0 << true << NTRIPError::InvalidConfig << 0;
    QTest::newRow("invalid-config-with-hint") << qint64(17000) << 0 << true << NTRIPError::InvalidConfig << 0;
    QTest::newRow("tls-certificate") << qint64(0) << 0 << true << NTRIPError::SslError << 0;
    QTest::newRow("request-rejected") << qint64(17000) << 0 << true << NTRIPError::RequestRejected << 0;
    QTest::newRow("not-rtcm") << qint64(0) << 0 << true << NTRIPError::InvalidStream << 0;
}

void NTRIPManagerTest::_retryPolicy()
{
    QFETCH(qint64, retryAfterMs);
    QFETCH(int, attempts);
    QFETCH(bool, enabled);
    QFETCH(NTRIPError, code);
    QFETCH(int, expectedDelayMs);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setConfiguration(mockCasterConfiguration(enabled));
    auto* transport = injectMockTransport(manager);
    manager._start();

    for (int attempt = 0; attempt < attempts; ++attempt) {
        const auto warmupDelay = std::chrono::milliseconds(1000 * (1 << attempt));
        _fail(transport, QStringLiteral("warmup"));
        transport = injectMockTransport(manager);
        QVERIFY(scheduler.advanceBy(warmupDelay));
        QCOMPARE(transport->startCount, 1);
    }

    _fail(transport, QStringLiteral("retry test"), code, std::chrono::milliseconds{retryAfterMs});
    QCOMPARE(manager.connectionStatus(), expectedDelayMs ? NTRIPManager::ConnectionStatus::Reconnecting : NTRIPManager::ConnectionStatus::Error);
    if (expectedDelayMs) {
        QVERIFY(manager.statusMessage().contains(QString::number(expectedDelayMs / 1000)));
        auto* retry = injectMockTransport(manager);
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(expectedDelayMs) - std::chrono::milliseconds(1)));
        QCOMPARE(retry->startCount, 0);
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
        QCOMPARE(retry->startCount, 1);
    }
    manager._stop();
    manager.setConfiguration(mockCasterConfiguration(true));
    auto* replacement = injectMockTransport(manager, true);
    manager._start();
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    _fail(replacement, QStringLiteral("fresh failure"));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(manager.statusMessage().contains(QStringLiteral("1s")));
}

void NTRIPManagerTest::_retryAfterCorrections_data()
{
    QTest::addColumn<NTRIPError>("code");
    QTest::newRow("missing-mountpoint") << NTRIPError::InvalidMountpoint;
    QTest::newRow("invalid-stream") << NTRIPError::InvalidStream;
}

void NTRIPManagerTest::_retryAfterCorrections()
{
    QFETCH(NTRIPError, code);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto* transport = injectMockTransport(manager, true);
    auto configuration = mockCasterConfiguration();
    configuration.filter.whitelist = QStringLiteral("1077");
    initialize(manager, configuration);
    // Even a filtered frame proves the mountpoint previously served corrections.
    transport->simulateRtcmData(rtcmMessage(1005), scheduler.nowMs());
    deliverQueuedCalls();
    _fail(transport, QStringLiteral("stream ended"));
    transport = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    _fail(transport, QStringLiteral("stream unavailable"), code);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);

    auto changed = manager.configuration();
    changed.connection.mountpoint = QStringLiteral("OTHER");
    transport = injectMockTransport(manager);
    manager.setConfiguration(changed);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    _fail(transport, QStringLiteral("stream unavailable"), code);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
}

void NTRIPManagerTest::_httpRetryPolicy_data()
{
    QTest::addColumn<QByteArray>("status");
    QTest::addColumn<bool>("retryable");
    QTest::newRow("retry-after") << QByteArray("503 Unavailable") << true;
    QTest::newRow("redirect") << QByteArray("301 Moved Permanently") << false;
    QTest::newRow("unknown-mountpoint") << QByteArray("404 Not Found") << false;
}

void NTRIPManagerTest::_httpRetryPolicy()
{
    QFETCH(QByteArray, status);
    QFETCH(bool, retryable);
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto configuration = mockCasterConfiguration();
    configuration.connection = caster.connectionConfig();
    manager.setConfiguration(configuration);
    manager._start();
    auto* connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.1"));
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*") + QString::fromLatin1(status.first(3))));
    const QByteArray response = "HTTP/1.1 " + status + "\r\nRetry-After: 17\r\nContent-Length: 0\r\n\r\n";
    QCOMPARE(connection->write(response), response.size());
    QTRY_VERIFY_WITH_TIMEOUT(manager.connectionStatus() != NTRIPManager::ConnectionStatus::Connecting, TestTimeout::shortMs());
    verifyExpectedLogMessage();
    QCOMPARE(manager.connectionStatus(), retryable ? NTRIPManager::ConnectionStatus::Reconnecting : NTRIPManager::ConnectionStatus::Error);
    auto* retry = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(17) - std::chrono::milliseconds(1)));
    QCOMPARE(retry->startCount, 0);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(retry->startCount, retryable ? 1 : 0);
}

void NTRIPManagerTest::_retryPublicationSuperseded()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setConfiguration(mockCasterConfiguration());
    auto* first = injectMockTransport(manager, true);
    manager._start();
    auto* replacement = injectMockTransport(manager);
    bool replaced = false;
    // An observer of the Reconnecting status restarts the manager; the retry already scheduled must not fire.
    connect(&manager, &NTRIPManager::connectionStatusChanged, this, [&]() {
        if (manager.connectionStatus() != NTRIPManager::ConnectionStatus::Reconnecting || std::exchange(replaced, true)) {
            return;
        }
        manager._stop();
        injectNextTransport(manager, replacement);
        manager._start();
    });
    _fail(first, QStringLiteral("superseded"), NTRIPError::HttpError, std::chrono::seconds(300));
    QVERIFY(replaced);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    QCOMPARE(replacement->startCount, 1);
    auto* unexpected = injectMockTransport(manager);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(300)));
    QCOMPARE(unexpected->startCount, 0);
}

void NTRIPManagerTest::_missingMountpointDoesNotStartTransport()
{
    NTRIPManager mgr;
    auto configuration = mockCasterConfiguration();
    configuration.connection.mountpoint.clear();
    mgr.setConfiguration(configuration);
    auto* transport = injectMockTransport(mgr, true);
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("Select a mountpoint")));
    mgr._start();
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(transport->startCount, 0);
    QVERIFY(mgr.statusMessage().contains(QStringLiteral("mountpoint")));
    verifyExpectedLogMessage();
}

void NTRIPManagerTest::_correctionIngressKeepsSessionAndIdentity()
{
    GPSCorrectionManager corrections;
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    NTRIPManager mgr(nullptr, nullptr, {.corrections = &corrections});
    auto configuration = mockCasterConfiguration(false);
    configuration.connection.username = QStringLiteral("private-user");
    configuration.connection.password = QStringLiteral("private-password");
    configuration.connection.useTls = true;
    mgr.setConfiguration(configuration);
    QCOMPARE(mgr.metaObject()->indexOfProperty("rtcmMavlink"), -1);
    auto* first = injectMockTransport(mgr);
    QSignalSpy observed(first, &NTRIPTransport::correctionFrameReceived);
    mgr.init();
    QCOMPARE(first->startCount, 0);
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    configuration.enabled = true;
    mgr.setConfiguration(configuration);
    QTRY_COMPARE_WITH_TIMEOUT(first->startCount, 1, TestTimeout::shortMs());
    const QByteArray frame = GPSTest::rtcmMessage(1005);
    const qint64 receivedAtMs = GPSTest::nowMs() - 10;
    first->simulateRtcmData(frame, receivedAtMs);
    QCOMPARE(observed.size(), 1);
    const auto result = frameAt(observed);
    QCOMPARE(result.data, frame);
    QCOMPARE(result.messageId, 1005);
    QCOMPARE(result.receivedAtMs, receivedAtMs);
    QVERIFY(result.valid);
    QVERIFY(routed.isEmpty());
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 1);
    QCOMPARE(routed[0], frame);
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(frame.size()));
    // The stream is named by the caster endpoint, without credentials.
    QTRY_COMPARE_WITH_TIMEOUT(corrections.selectedStream().instanceId, QStringLiteral("ntrips://caster.example.com:2101/TEST"), TestTimeout::shortMs());
    QCOMPARE(corrections.selectedStream().source, static_cast<int>(GPSCorrectionSettings::Ntrip));

    first->simulateRtcmData(frame);
    mgr._stop();
    auto* second = injectMockTransport(mgr);
    mgr._start();
    deliverQueuedCalls();
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    QCOMPARE(routed.size(), 1);
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(frame.size()));
    const qint64 expiredAgeMs = GPSCorrectionSelector::FRESHNESS_TIMEOUT.count() + 6000;
    const qint64 expiredAtMs = GPSTest::nowMs() - expiredAgeMs;
    second->simulateRtcmData(frame, expiredAtMs);
    QCOMPARE(mgr.connectionStats()->messagesReceived(), quint32(0));
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 1);
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(frame.size()));
    QCOMPARE(mgr.connectionStats()->messagesReceived(), quint32(1));
    QCOMPARE(mgr.connectionStats()->bytesReceived(), quint64(frame.size()));
    QVERIFY(mgr.connectionStats()->correctionAgeSec() >= expiredAgeMs / 1000.0);
    QVERIFY(mgr.connectionStats()->dataStale());

    // How older frames age the statistics is NTRIPConnectionStatsTest's.
    second->simulateRtcmData(frame);
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 2);
    QCOMPARE(routed[1], frame);
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(2 * frame.size()));
    QCOMPARE(mgr.connectionStats()->messagesReceived(), quint32(2));
    QVERIFY(mgr.connectionStats()->correctionAgeSec() < 1.0);
    QVERIFY(!mgr.connectionStats()->dataStale());
}

void NTRIPManagerTest::_waitingForFirstCorrections()
{
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    bool available = false;
    NTRIPManager manager(nullptr, &scheduler, {.corrections = &corrections});
    manager.setGgaPositionProvider(NTRIPGgaReporter::PositionSource::VehicleGPS, [&]() { return available ? ggaObservation(QGeoCoordinate(47, 8)) : std::nullopt; });
    auto configuration = mockCasterConfiguration();
    configuration.connection = caster.connectionConfig();
    initialize(manager, configuration);
    auto* connection = caster.waitForConnection();
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest().startsWith("GET /TEST HTTP/1.1"));
    const QByteArray response = "HTTP/1.1 200 OK\r\n\r\n";
    QCOMPARE(connection->write(response), response.size());
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected, TestTimeout::mediumMs());
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(3)));
    QVERIFY(manager.statusMessage().contains(QStringLiteral("waiting for a position")));
    QCOMPARE(connection->peer->bytesAvailable(), 0);

    available = true;
    QVERIFY(scheduler.advanceBy(NTRIPGgaReporter::FAST_RETRY_INTERVAL));
    QTRY_VERIFY_WITH_TIMEOUT(connection->peer->canReadLine(), TestTimeout::mediumMs());
    const auto gga = connection->peer->readLine();
    QVERIFY(checksumValid(gga));
    QVERIFY(gga.startsWith("$GPGGA,"));
    const auto fields = gga.split(',');
    QCOMPARE(fields.size(), 15);
    QVERIFY(fields.at(NMEA::Field::GGA_ALTITUDE).isEmpty());
    QVERIFY(manager.statusMessage().contains(QStringLiteral("waiting for corrections")));

    QVERIFY(scheduler.advanceBy(std::chrono::seconds(90)));
    const auto frame = rtcmMessage(1005);
    QCOMPARE(connection->write(frame), frame.size());
    QTRY_COMPARE_WITH_TIMEOUT(routed, QList<QByteArray>{frame}, TestTimeout::mediumMs());
    QCOMPARE(manager.statusMessage(), NTRIPManager::tr("Connected"));
}

void NTRIPManagerTest::_ggaSettingsUseInjectedProviders()
{
    using Source = NTRIPGgaReporter::PositionSource;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto configuration = mockCasterConfiguration();
    configuration.gga = {Source::VehicleGPS, std::chrono::seconds{60}};
    manager.setConfiguration(configuration);
    manager.setGgaPositionProvider(Source::VehicleGPS, []() { return ggaObservation(QGeoCoordinate(47, 8, 500)); });
    manager.setGgaPositionProvider(Source::GCSPosition, []() { return ggaObservation(QGeoCoordinate(48, 9, 600)); });
    auto* transport = injectMockTransport(manager, true);
    manager.init();
    QCOMPARE(manager.ggaSource(), NTRIPGgaReporter::tr("Vehicle GPS"));
    QCOMPARE(transport->sentNmea.size(), 1);
    QSignalSpy transitions(&manager, &NTRIPManager::connectionStatusChanged);

    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("Inject GGA position providers before initializing NTRIP")));
    manager.setGgaPositionProvider(Source::GCSPosition, []() { return std::optional<GPSObservation>{}; });
    verifyExpectedLogMessage();
    configuration.gga = {Source::GCSPosition, std::chrono::seconds{1}};
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds{1}));
    QCOMPARE(manager.ggaSource(), NTRIPGgaReporter::tr("GCS Position"));
    QVERIFY(transport->sentNmea.size() >= 2);
    QCOMPARE(transport->startCount, 1);
    QCOMPARE(transport->stopCount, 0);
    QVERIFY(transitions.isEmpty());
    manager._stop();
}

void NTRIPManagerTest::_mountpointChangeReplacesStream()
{
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    NTRIPManager mgr(nullptr, &scheduler, {.corrections = &corrections});
    auto configuration = mockCasterConfiguration();
    configuration.filter.whitelist = QStringLiteral("1005");
    mgr.setConfiguration(configuration);
    auto* first = injectMockTransport(mgr, true);
    int stops = 0;
    first->onStop = [&]() { ++stops; };
    mgr.init();
    QCOMPARE(first->startCount, 1);
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    first->simulateRtcmData(GPSTest::rtcmMessage(1005), scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 1);

    auto* second = injectMockTransport(mgr, true);
    auto changed = configuration;
    changed.connection.mountpoint = QStringLiteral("REPLACEMENT");
    mgr.setConfiguration(changed);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(stops, 1);
    QCOMPARE(second->startCount, 1);
    QCOMPARE(second->stopCount, 0);
    const auto frame = GPSTest::rtcmMessage(1005);
    second->simulateRtcmData(frame, scheduler.nowMs() - 10);
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 2);
    QCOMPARE(routed[1], frame);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(100)));
    QCOMPARE(corrections.selectedStream().instanceId, QStringLiteral("ntrip://caster.example.com:2101/REPLACEMENT"));
    changed.enabled = false;
    mgr.setConfiguration(changed);
    mgr.setConfiguration(changed);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(mgr.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(100)));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Inactive);
}

void NTRIPManagerTest::_messageFilter_data()
{
    QTest::addColumn<QString>("filter");
    QTest::addColumn<QList<int>>("expected");
    QTest::newRow("blank") << QStringLiteral(" ") << QList<int>{1, 1005, 1077, 4095};
    QTest::newRow("bounds") << QStringLiteral("1,4095") << QList<int>{1, 4095};
    QTest::newRow("repeated") << QStringLiteral(" 1005,, 1077,1005,") << QList<int>{1005, 1077};
    QTest::newRow("invalid-entry") << QStringLiteral("1005,abc,1077") << QList<int>{};
    QTest::newRow("bad-separator") << QStringLiteral("1005;1077") << QList<int>{};
    QTest::newRow("commas-only") << QStringLiteral(", ,") << QList<int>{};
    QTest::newRow("zero") << QStringLiteral("0,1005") << QList<int>{};
    QTest::newRow("negative") << QStringLiteral("-1") << QList<int>{};
    QTest::newRow("too-large") << QStringLiteral("1005,4096") << QList<int>{};
}

void NTRIPManagerTest::_messageFilter()
{
    QFETCH(QString, filter);
    QFETCH(QList<int>, expected);
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    NTRIPManager manager(nullptr, &scheduler, {.corrections = &corrections});
    auto config = mockCasterConfiguration();
    config.filter.whitelist = filter;
    auto* transport = injectMockTransport(manager, true);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    initialize(manager, config);
    for (const int id : {1, 1005, 1077, 4095}) {
        transport->simulateRtcmData(rtcmMessage(id), scheduler.nowMs());
    }
    deliverQueuedCalls();
    QList<QByteArray> frames;
    for (const int id : expected) {
        frames.append(rtcmMessage(id));
    }
    QCOMPARE(routed, frames);
    QCOMPARE(manager.connectionStats()->messagesReceived(), quint32(4));
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    QCOMPARE(manager.messageFilterError().isEmpty(), !expected.isEmpty());
}

void NTRIPManagerTest::_unmatchedFilterPreview()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto config = mockCasterConfiguration();
    config.filter.whitelist = QStringLiteral("1006");
    auto* transport = injectMockTransport(manager, true);
    initialize(manager, config);
    for (const int id : {1127, 1077, 1005, 1087, 1097, 1074, 1084, 1094, 1077}) {
        transport->simulateRtcmData(rtcmMessage(id), scheduler.nowMs());
    }
    deliverQueuedCalls();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    const QString ids = QStringLiteral("1005, 1074, 1077, 1084, 1087, 1094, 1097, 1127");
    QVERIFY(manager.messageFilterError().contains(ids));
    QVERIFY(!manager.messageFilterError().contains(QStringLiteral("...")));

    transport->simulateRtcmData(rtcmMessage(1230), scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QVERIFY(manager.messageFilterError().contains(ids + QStringLiteral(", ...")));
    QVERIFY(!manager.messageFilterError().contains(QStringLiteral("1230")));

    // Only the display is truncated; an ID beyond the preview still matches.
    config.filter.whitelist = QStringLiteral("1230");
    manager.setConfiguration(config);
    QVERIFY(manager.messageFilterError().isEmpty());
}

void NTRIPManagerTest::_filterChangesWhileStreaming()
{
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    NTRIPManager manager(nullptr, &scheduler, {.corrections = &corrections});
    auto* transport = injectMockTransport(manager, true);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    auto config = mockCasterConfiguration();
    config.filter.whitelist = QStringLiteral("1005");
    initialize(manager, config);
    const auto frame = rtcmMessage(1077);
    transport->simulateRtcmData(frame, scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QVERIFY(routed.isEmpty());
    QVERIFY(corrections.messageCounts().isEmpty());
    QVERIFY(manager.messageFilterError().contains(QStringLiteral("1077")));
    QVERIFY(!manager.connectionStats()->dataStale());

    config.filter.whitelist = QStringLiteral("1077");
    manager.setConfiguration(config);
    transport->simulateRtcmData(frame, scheduler.nowMs());
    const auto station = rtcmStation1005();
    transport->simulateRtcmData(station, scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(routed, QList<QByteArray>{frame});
    QVERIFY(manager.messageFilterError().isEmpty());
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(corrections.selectedStream().instanceId, QStringLiteral("ntrip://caster.example.com:2101/TEST"));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 1}}));
    QVERIFY(!corrections.basePosition().isValid());
    QCOMPARE(manager.connectionStats()->messageCountsById(), (QList<RTCMMessageCount>{{1005, 1}, {1077, 2}}));

    config.filter.whitelist = QStringLiteral("1077,invalid");
    manager.setConfiguration(config);
    transport->simulateRtcmData(frame, scheduler.nowMs());
    deliverQueuedCalls();
    QCOMPARE(routed.size(), 1);
    QVERIFY(!manager.messageFilterError().isEmpty());
    config.filter.whitelist = QStringLiteral("1005");
    manager.setConfiguration(config);
    QVERIFY(manager.messageFilterError().isEmpty());
    // The last 1005 expires one statistics tick before the last 1077.
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT - std::chrono::seconds(1)));
    QVERIFY(!manager.connectionStats()->dataStale());
    QVERIFY(manager.messageFilterError().contains(QStringLiteral("1077")));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QVERIFY(manager.connectionStats()->dataStale());
    QVERIFY(manager.messageFilterError().isEmpty());
    transport->simulateRtcmData(station, scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(100)));
    QCOMPARE(routed, (QList<QByteArray>{frame, station}));
    QVERIFY(corrections.basePosition().isValid());
    QCOMPARE(transport->startCount, 1);
    QCOMPARE(transport->stopCount, 0);
}

void NTRIPManagerTest::_transportDiagnosticsReachManager()
{
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    GPSCorrectionManager corrections;
    NTRIPManager mgr(nullptr, nullptr, {.corrections = &corrections});
    auto configuration = mockCasterConfiguration();
    configuration.connection = caster.connectionConfig();
    configuration.filter.whitelist = QStringLiteral("1005");
    mgr.setConfiguration(configuration);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    mgr._start();
    auto* connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.1"));
    const auto accepted = GPSTest::rtcmMessage(1005);
    const auto filtered = GPSTest::rtcmMessage(1077);
    auto rejected = GPSTest::rtcmMessage(1087);
    rejected.back() ^= 1;
    expectLogMessage("GPS.NTRIPHttpTransport", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid RTCM frame")));
    const QByteArray response = okChunkedResponse(accepted + filtered + rejected, false);
    QCOMPARE(connection->write(response), response.size());
    QTRY_COMPARE_WITH_TIMEOUT(mgr.connectionStats()->messagesReceived(), quint32(2), TestTimeout::shortMs());
    verifyExpectedLogMessage();
    deliverQueuedCalls();
    // Only the whitelisted valid frame reaches vehicles; the filtered and the corrupt one do not.
    QCOMPARE(routed, QList<QByteArray>{accepted});

    // The existing socket keeps receiving frames while an invalid filter blocks all NTRIP forwarding.
    const auto chunk = httpChunk(filtered);
    configuration.filter.whitelist = QStringLiteral("1077;1087");
    mgr.setConfiguration(configuration);
    QCOMPARE(connection->write(chunk), chunk.size());
    QTRY_COMPARE_WITH_TIMEOUT(mgr.connectionStats()->messagesReceived(), quint32(3), TestTimeout::shortMs());
    QCOMPARE(routed.size(), 1);
    configuration.filter.whitelist.clear();
    mgr.setConfiguration(configuration);
    QCOMPARE(connection->write(chunk), chunk.size());
    QTRY_COMPARE_WITH_TIMEOUT(routed.size(), 2, TestTimeout::shortMs());
    QCOMPARE(routed.last(), filtered);
    mgr._stop();
}

void NTRIPManagerTest::_version1CasterIsRemembered()
{
    using Status = NTRIPManager::ConnectionStatus;
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto configuration = mockCasterConfiguration();
    configuration.connection = caster.connectionConfig();
    QList<Status> observed;
    connect(&manager, &NTRIPManager::connectionStatusChanged, this, [&]() { observed.append(manager.connectionStatus()); });
    QSignalSpy casters(&manager, &NTRIPManager::version1CastersChanged);
    const QRegularExpression failure(QStringLiteral("NTRIP error:"));

    // The caster closes the request and serves its repeat in NTRIP version 1 form: one attempt, and not a failed one.
    expectLogMessage("GPS.NTRIP.NTRIPHttpSession", QtWarningMsg, repeatedInVersion1());
    initialize(manager, configuration);
    auto* connection = caster.waitForVersion1Request(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    verifyExpectedLogMessage();
    const QByteArray stream = "ICY 200 OK\r\n" + GPSTest::rtcmMessage(1005);
    QCOMPARE(connection->write(stream), stream.size());
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStats()->messagesReceived(), quint32(1), TestTimeout::shortMs());
    QCOMPARE(observed, (QList<Status>{Status::Connecting, Status::Connected}));
    // The settings are given the caster to keep for the next run.
    QCOMPARE(casters.size(), 1);
    QCOMPARE(casters.constLast().constFirst().toString(), configuration.connection.url(false).toString());
    QCOMPARE(manager.configuration().version1Casters, configuration.connection.url(false).toString());

    // The mountpoint browser now asks this caster in version 1 form at once.
    manager.fetchMountpoints();
    auto* fetch = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(fetch && fetch->peer);
    QVERIFY(fetch->waitForRequest(TestTimeout::shortMs()).startsWith("GET / HTTP/1.0\r\n"));
    manager.sourceTableController()->cancel();

    // So does a reconnect.
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, failure);
    connection->disconnectFromHost();
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Reconnecting, TestTimeout::shortMs());
    verifyExpectedLogMessage();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.0\r\n"));

    // A version 1 request the caster closes without an answer is not repeated, and the next attempt starts over.
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, failure);
    connection->disconnectFromHost();
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Reconnecting, TestTimeout::shortMs());
    verifyExpectedLogMessage();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(2)));
    connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.1\r\n"));
    QCOMPARE(casters.size(), 2);
    QVERIFY(casters.constLast().constFirst().toString().isEmpty());
    manager.shutdown();
}

void NTRIPManagerTest::_savedVersion1CasterIsAskedInThatFormAtOnce()
{
    using Status = NTRIPManager::ConnectionStatus;
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    auto configuration = mockCasterConfiguration();
    configuration.connection = caster.connectionConfig();
    // As an earlier run reported the caster, and the settings kept it.
    configuration.version1Casters = configuration.connection.url(false).toString();
    QSignalSpy casters(&manager, &NTRIPManager::version1CastersChanged);

    initialize(manager, configuration);
    auto* connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.0\r\n"));
    QVERIFY(casters.isEmpty());

    // The caster no longer takes that form, and refuses it instead of closing the connection: it is forgotten, so
    // that the settings do not keep it for ever.
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:")));
    const QByteArray refusal = "HTTP/1.1 400 Bad Request\r\n\r\n";
    QCOMPARE(connection->write(refusal), refusal.size());
    connection->disconnectFromHost();
    QTRY_COMPARE_WITH_TIMEOUT(manager.connectionStatus(), Status::Error, TestTimeout::shortMs());
    verifyExpectedLogMessage();
    QCOMPARE(casters.size(), 1);
    QVERIFY(casters.constFirst().constFirst().toString().isEmpty());
    QVERIFY(manager.configuration().version1Casters.isEmpty());

    // The next attempt asks in version 2 form again.
    manager.retryNTRIP();
    connection = caster.waitForConnection(TestTimeout::shortMs());
    QVERIFY(connection && connection->peer);
    QVERIFY(connection->waitForRequest(TestTimeout::shortMs()).startsWith("GET /TEST HTTP/1.1\r\n"));
    manager.shutdown();
}

void NTRIPManagerTest::_receiveToTheLimit(MockNTRIPTransport* transport, qint64 bytes)
{
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("stopped at the data limit")));
    receive(transport, bytes);
    verifyExpectedLogMessage();
}

bool NTRIPManagerTest::_failAttempts(NTRIPManager& manager, ManualScheduler& scheduler, QPointer<MockNTRIPTransport>& latest, int times)
{
    for (int attempt = 0; attempt < times; ++attempt) {
        const MockNTRIPTransport* const failed = latest;
        _fail(latest, QStringLiteral("unreachable"));
        // No delay between attempts is longer.
        if (manager.connectionStatus() != NTRIPManager::ConnectionStatus::Reconnecting || !scheduler.advanceBy(std::chrono::seconds(30)) || latest == failed) {
            return false;
        }
    }
    return true;
}

void NTRIPManagerTest::_failoverGoesOnAfterThreeFailures_data()
{
    QTest::addColumn<bool>("failover");
    QTest::newRow("on") << true;
    // Saved casters alone change nothing: the entered caster is retried as before.
    QTest::newRow("off") << false;
}

void NTRIPManagerTest::_failoverGoesOnAfterThreeFailures()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(bool, failover);
    const QString entered = mockCasterConfiguration().connection.host;
    const QString suffix = QStringLiteral(" (saved caster Backup)");
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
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

void NTRIPManagerTest::_failoverLeavesAWrongLoginToTheUser()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup"))}));
    // What is wrong with the caster that is entered is for the user to see, not to be hidden by another caster.
    _fail(attempts.latest, QStringLiteral("check username and password"), NTRIPError::AuthFailed);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(manager.statusMessage(), QStringLiteral("check username and password"));
    QVERIFY(scheduler.advanceBy(NTRIPFailure::MAX_RETRY_AFTER));
    QCOMPARE(attempts.hosts.size(), 1);
}

void NTRIPManagerTest::_failoverLeavesOutASavedCasterThatRefuses()
{
    using Status = NTRIPManager::ConnectionStatus;
    const QString entered = mockCasterConfiguration().connection.host;
    const QString third = QStringLiteral("third.example.com");
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup")), savedCaster(QStringLiteral("Third"), third)}));
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 3));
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
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(30)));
    QCOMPARE(attempts.hosts.last(), third);

    // After the last saved caster comes the entered one again, and then the saved casters without the one left out.
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 3));
    QCOMPARE(attempts.hosts.last(), entered);
    QVERIFY(!manager.statusMessage().contains(QStringLiteral("saved caster")));
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 3));
    QCOMPARE(attempts.hosts.last(), third);
    QVERIFY(manager.failoverIssues().first().contains(QStringLiteral("rejected")));
    auto updated = manager.configuration();
    updated.savedCasters.first().connection.password = QStringLiteral("new");
    manager.setConfiguration(updated);
    QVERIFY(manager.failoverIssues().first().isEmpty());
    QCOMPARE(attempts.hosts.count(kBackupHost), 1);
    manager.shutdown();
}

void NTRIPManagerTest::_failoverTakesOnlyCastersItCanUse_data()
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

void NTRIPManagerTest::_failoverTakesOnlyCastersItCanUse()
{
    QFETCH(NTRIPManager::SavedCaster, caster);
    QFETCH(bool, used);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    QList<NTRIPConnectionConfig> attempted;
    QPointer<MockNTRIPTransport> latest;
    manager.setTransportFactory([&](const NTRIPManager::Configuration& configuration, QObject* parent) {
        attempted.append(configuration.connection);
        latest = new MockNTRIPTransport(parent);
        return latest.data();
    });
    const auto configuration = failoverConfiguration({caster});
    initialize(manager, configuration);
    QVERIFY(_failAttempts(manager, scheduler, latest, 3));
    QCOMPARE(manager.failoverIssues().size(), 1);
    QCOMPARE(manager.failoverIssues().first().isEmpty(), used);
    QCOMPARE(attempted.size(), 4);
    QCOMPARE(attempted.last(), used ? caster.connection : configuration.connection);
    QCOMPARE(manager.statusMessage().endsWith(QStringLiteral("(saved caster Backup)")), used);
    manager.shutdown();
}

void NTRIPManagerTest::_failoverDropsAnotherCastersRetryAfter()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
    initialize(manager, failoverConfiguration({savedCaster(QStringLiteral("Backup"))}));
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 2));
    // The entered caster asks to be left alone for five minutes, which says nothing of the next caster.
    _fail(attempts.latest, QStringLiteral("busy"), NTRIPError::HttpError, std::chrono::seconds(300));
    QVERIFY(manager.statusMessage().contains(QStringLiteral("in 4s: busy")));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(4)));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    // On the caster that asks, it still holds.
    _fail(attempts.latest, QStringLiteral("busy too"), NTRIPError::HttpError, std::chrono::seconds(300));
    QVERIFY(manager.statusMessage().contains(QStringLiteral("in 300s: busy too")));
    manager.shutdown();
}

void NTRIPManagerTest::_retryAfterSurvivesFailover()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
    auto alias = savedCaster(QStringLiteral("Other stream"), mockCasterConfiguration().connection.host);
    alias.connection.mountpoint = QStringLiteral("OTHER");
    alias.connection.username = QStringLiteral("other");
    initialize(manager, failoverConfiguration({alias, savedCaster(QStringLiteral("Backup"))}));
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 2));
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

void NTRIPManagerTest::_retryAfterSurvivesResuming_data()
{
    QTest::addColumn<bool>("vehicle");
    QTest::newRow("network-returns") << false;
    QTest::newRow("vehicle-returns") << true;
}

void NTRIPManagerTest::_retryAfterSurvivesResuming()
{
    using namespace std::chrono_literals;
    QFETCH(bool, vehicle);
    ManualScheduler scheduler;
    FakeNetworkMonitor network(true);
    NTRIPManager manager(nullptr, &scheduler, {.network = &network});
    Attempts attempts(manager);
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

void NTRIPManagerTest::_unrelatedChangesKeepBackup()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    auto config = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, config);
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 2));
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
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    config.savedCasters.move(0, 1);
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    config.savedCasters.removeLast();
    manager.setConfiguration(config);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(attempts.hosts.size(), 4);
    QCOMPARE(attempts.latest, active);
    QCOMPARE(active->stopCount, 0);
}

void NTRIPManagerTest::_failoverStartsAgainFromTheEnteredCaster_data()
{
    QTest::addColumn<int>("action");
    QTest::newRow("disconnect-and-connect") << 0;
    QTest::newRow("active-backup-removed") << 1;
    QTest::newRow("active-backup-edited") << 4;
    QTest::newRow("failover-turned-off") << 2;
    QTest::newRow("mountpoint-change") << 3;
}

void NTRIPManagerTest::_failoverStartsAgainFromTheEnteredCaster()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(int, action);
    const QString entered = mockCasterConfiguration().connection.host;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, configuration);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // While the entered caster is in use, the saved casters can change without a word to the stream.
    configuration.savedCasters.append(savedCaster(QStringLiteral("Third"), QStringLiteral("third.example.com")));
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(attempts.hosts, QStringList{entered});

    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 3));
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
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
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
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(attempts.hosts.size(), before + 1);
    QCOMPARE(attempts.hosts.last(), entered);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QVERIFY(!manager.statusMessage().contains(QStringLiteral("saved caster")));
    manager.shutdown();
}

void NTRIPManagerTest::_casterChangeClearsListAndPendingFetch()
{
    ScriptedNTRIPCaster caster;
    QVERIFY(caster.isListening());
    NTRIPManager manager;
    auto config = mockCasterConfiguration(false);
    config.connection = caster.connectionConfig();
    manager.setConfiguration(config);
    auto* const controller = manager.sourceTableController();
    manager.fetchMountpoints();
    QVERIFY(caster.serveSourceTable(QStringLiteral("STR;BASE;Station\r\nENDSOURCETABLE\r\n")));
    QTRY_COMPARE_WITH_TIMEOUT(controller->mountpointCount(), 1, TestTimeout::mediumMs());
    controller->setMountpointFilter(QStringLiteral("BASE"));

    config.connection.mountpoint = QStringLiteral("BASE");
    manager.setConfiguration(config);
    QCOMPARE(controller->mountpointCount(), 1);
    config.connection = connectionConfig(1);
    manager.setConfiguration(config);
    QCOMPARE(controller->mountpointCount(), 0);
    QVERIFY(controller->mountpointFilter().isEmpty());

    config.connection = caster.connectionConfig();
    manager.setConfiguration(config);
    manager.fetchMountpoints();
    QCOMPARE(controller->fetchStatus(), NTRIPSourceTableController::FetchStatus::InProgress);
    config.connection.username = QStringLiteral("another");
    manager.setConfiguration(config);
    QCOMPARE(controller->fetchStatus(), NTRIPSourceTableController::FetchStatus::Idle);
}

void NTRIPManagerTest::_vehicleGateWaitsForAVehicle()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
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

void NTRIPManagerTest::_vehicleGateHoldsThroughAShortLoss()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    Attempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    const QPointer<MockNTRIPTransport> stream = attempts.latest;

    // A link that drops and comes back does not restart the stream.
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VehicleHold - std::chrono::milliseconds(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    manager.setVehicleConnected(true);
    QVERIFY(scheduler.advanceBy(std::chrono::minutes(1)));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(stream->stopCount, 0);
    QCOMPARE(attempts.hosts.size(), 1);

    // Without a vehicle for the whole hold, counted from when the last one left, the stream ends.
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(VehicleHold - std::chrono::milliseconds(1)));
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

void NTRIPManagerTest::_vehicleGateFollowsTheOption()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    auto configuration = mockCasterConfiguration();
    initialize(manager, configuration);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // Turned on without a vehicle, it ends the stream as any settings change does: the hold is for a lost link.
    configuration.requireVehicle = true;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(manager.connectionStatus(), Status::Reconnecting);
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QCOMPARE(attempts.hosts.size(), 1);

    configuration.requireVehicle = false;
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(attempts.hosts.size(), 2);
    manager.shutdown();
}

void NTRIPManagerTest::_vehicleGateWaitsInsteadOfRetrying()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    Attempts attempts(manager);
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

void NTRIPManagerTest::_dataLimitWarning()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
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
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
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

void NTRIPManagerTest::_dataCapEndsTheConnection()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    initialize(manager, dataCapConfiguration(1));
    const QPointer<MockNTRIPTransport> stream = attempts.latest;

    // What arrives counts whether or not it holds a correction: the limit is on what the link carries.
    receive(stream, MB - 1);
    QCOMPARE(manager.connectionStatus(), Status::Connected);
    QCOMPARE(manager.connectionStats()->bytesReceived(), quint64(0));
    _receiveToTheLimit(stream, 1);
    QCOMPARE(manager.connectionStatus(), Status::Error);
    QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
    QVERIFY(!stream || stream->stopCount == 1);

    // It stays ended: nothing reconnects.
    QVERIFY(scheduler.advanceBy(std::chrono::hours(1)));
    QCOMPARE(attempts.hosts.size(), 1);
    QCOMPARE(manager.connectionStatus(), Status::Error);
}

void NTRIPManagerTest::_dataCapCountsOneRunOfTheConnection()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    Attempts attempts(manager, true);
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

void NTRIPManagerTest::_dataCapEndsWithConnectOrAHigherCap_data()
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

void NTRIPManagerTest::_dataCapEndsWithConnectOrAHigherCap()
{
    using Status = NTRIPManager::ConnectionStatus;
    QFETCH(int, action);
    QFETCH(qint64, allowance);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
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
        QVERIFY(scheduler.advanceBy(SettingsDebounce));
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
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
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

void NTRIPManagerTest::_dataCapLoweredBelowTheCount()
{
    using Status = NTRIPManager::ConnectionStatus;
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    auto configuration = dataCapConfiguration(0);
    initialize(manager, configuration);
    receive(attempts.latest, 2 * MB);
    QCOMPARE(manager.connectionStatus(), Status::Connected);

    // A limit set below what has arrived ends the connection as it would have.
    configuration.dataCapMB = 1;
    manager.setConfiguration(configuration);
    expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("stopped at the data limit")));
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    verifyExpectedLogMessage();
    QCOMPARE(manager.connectionStatus(), Status::Error);
    QCOMPARE(manager.statusMessage(), kStoppedAtOneMB);
    QCOMPARE(attempts.hosts.size(), 1);
}

void NTRIPManagerTest::_dataCapAcrossFailover()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
    auto config = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    config.dataCapMB = 1;
    initialize(manager, config);
    receive(attempts.latest, MB / 2);
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.50 of 1 MB"));
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 3));
    QCOMPARE(attempts.hosts.last(), kBackupHost);
    _receiveToTheLimit(attempts.latest, MB / 2);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(manager.dataUsage(), QStringLiteral("1.00 of 1 MB"));
    manager.retryNTRIP();
    QCOMPARE(attempts.hosts.last(), config.connection.host);
    QCOMPARE(manager.dataUsage(), QStringLiteral("0.00 of 1 MB"));
}

void NTRIPManagerTest::_dataCapStopsSocketReads()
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

void NTRIPManagerTest::_vehicleLostDuringBackoff()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    manager.setVehicleConnected(true);
    Attempts attempts(manager, true);
    initialize(manager, vehicleGateConfiguration());
    _fail(attempts.latest, QStringLiteral("unreachable"));
    manager.setVehicleConnected(false);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    QCOMPARE(manager.statusMessage(), kWaitingForVehicle);
    QCOMPARE(attempts.hosts.size(), 1);
    manager.setVehicleConnected(true);
    QCOMPARE(attempts.hosts.size(), 2);
}

void NTRIPManagerTest::_correctionLossDuringFailover()
{
    CorrectionFixture fixture(std::nullopt);
    fixture.links.first().vehicles = {{1, true}};
    NTRIPManager manager(nullptr, &fixture.scheduler, {.corrections = &fixture.corrections});
    Attempts attempts(manager, true);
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

void NTRIPManagerTest::_removedBackupCannotStartDuringDebounce()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager);
    auto configuration = failoverConfiguration({savedCaster(QStringLiteral("Backup"))});
    initialize(manager, configuration);
    QVERIFY(_failAttempts(manager, scheduler, attempts.latest, 2));
    _fail(attempts.latest, QStringLiteral("unreachable"));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(4) - std::chrono::milliseconds(1)));
    configuration.savedCasters.clear();
    manager.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(SettingsDebounce));
    QCOMPARE(attempts.hosts.size(), 4);
    QVERIFY(!attempts.hosts.contains(kBackupHost));
}

void NTRIPManagerTest::_limitEditedDuringBackoff()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    Attempts attempts(manager, true);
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

UT_REGISTER_TEST_LIGHTWEIGHT(NTRIPManagerTest, TestLabel::Unit)
