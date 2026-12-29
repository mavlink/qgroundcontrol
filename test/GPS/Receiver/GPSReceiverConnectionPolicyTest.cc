#include "GPSReceiverConnectionPolicyTest.h"

#include <utility>

#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>

#include "GPSReceiver.h"
#include "GPSReceiverConnectionPolicy.h"
#include "GPSReceiverMemory.h"
#include "GPSReceiverSerialPorts.h"
#include "GPSTransport.h"
#include "ManualScheduler.h"
#include "PositionManager.h"
#include "QGCFileHelper.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"

using namespace GPSTest;

namespace {

constexpr const char* kReceiverLog = "GPS.Receiver.GPSReceiver";

GPSReceiver::Configuration tcpConfiguration(bool autoConnect = true)
{
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    configuration.autoConnect = autoConnect;
    return configuration;
}

#ifndef QGC_NO_SERIAL_LINK
/// A configured base without a saved device, which Connect automatically discovers on USB.
GPSReceiver::Configuration discoveryConfiguration()
{
    return GPSTest::serialConfiguration(gpsReceiverManufacturerForType(GPSType::ublox), {}, 115200);
}

GPSReceiver::Configuration savedSerialConfiguration(bool autoConnect = true)
{
    auto configuration = GPSTest::serialConfiguration(kPassiveManufacturer, QStringLiteral("/test/saved"), 4800);
    configuration.autoConnect = autoConnect;
    return configuration;
}
#endif

/// A receiver whose workers are scripted, over a clock the test advances and, with serial links, serial devices the
/// test plugs in.
struct PolicyHarness
{
#ifdef QGC_NO_SERIAL_LINK
    explicit PolicyHarness(const GPSReceiver::Configuration& configuration)
        : scripted(&scheduler)
#else
    explicit PolicyHarness(const GPSReceiver::Configuration& configuration, QList<SerialPortManager::Port> listed = {})
        : serial(std::move(listed))
        , scripted(&scheduler, {.serialPorts = &serial.manager})
#endif
    {
        receiver.setConfiguration(configuration);
    }

    ~PolicyHarness()
    {
        receiver.shutdown();
        releaseRetired();
    }

    ScriptedReceiverWorker* worker() const { return scripted.workers.current(); }

    qsizetype attempts() const { return scripted.workers.count(); }

    void update() { receiver.tick(); }

    /// Runs discovery past the delay before a listed port is connected.
    [[nodiscard]] bool discover()
    {
        update();
        const bool advanced = scheduler.advanceBy(std::chrono::seconds(6));
        update();
        return advanced;
    }

    void releaseRetired() const { scripted.workers.finishRetired(); }

    ManualScheduler scheduler;
#ifndef QGC_NO_SERIAL_LINK
    TestSerialPorts serial;
    SerialPortManager& ports = serial.manager;
#endif
    ScriptedGPSReceiver scripted;
    GPSReceiver& receiver = scripted.receiver;
};

}  // namespace

void GPSReceiverConnectionPolicyTest::_failSession(ScriptedReceiverWorker* worker, GPSConnectionError error, const QString& log, const QString& detail)
{
    QVERIFY(worker);
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(log));
    worker->fail(error, detail);
    verifyExpectedLogMessage();
}

bool GPSReceiverConnectionPolicyTest::_retryPending(const GPSReceiver& receiver)
{
    return receiver._connection->_retryDeadlineUs.has_value();
}

void GPSReceiverConnectionPolicyTest::_detectionHistory()
{
    auto configuration = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    useTcp(configuration);
    configuration.tcpHost = QStringLiteral("Detector.test");
    const auto key = QStringLiteral("GPS/Detection/Base/") + QGCFileHelper::computeHash("tcp:detector.test:2101");
    const auto cleanup = qScopeGuard([&key] { QSettings().remove(key); });
    QSettings().setValue(key, QStringList{QStringLiteral("unknown"), QStringLiteral("0")});
    {
        PolicyHarness harness(configuration);
        harness.update();
        auto* worker = harness.worker();
        QVERIFY(worker);
        QCOMPARE(worker->capturedConfig().preferred.baud, 0u);
        emit worker->baudProbeStarted(115200, 1, 1, GPSType::automatic);
        deliverQueuedCalls();
        QVERIFY(harness.receiver.statusText().contains(QStringLiteral("Listening at 115200 baud")));
        emit worker->baudProbeStarted(115200, 1, 1, GPSType::ublox);
        deliverQueuedCalls();
        QVERIFY(harness.receiver.statusText().contains(QStringLiteral("u-blox (UBX) at 115200 baud")));
        worker->detected(GPSType::ublox);
        QVERIFY(!harness.receiver.statusText().contains(QStringLiteral("Checking")));
        // A change to the next connection must not redirect the in-flight result.
        auto other = configuration;
        ++other.tcpPort;
        harness.receiver.setConfiguration(other);
        worker->ready(QStringLiteral("NEO-F9P"), 115200);
        harness.receiver.disconnectReceiver();
        QVERIFY(harness.receiver.connectReceiver());
        QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 0u);
    }
    configuration.tcpHost = configuration.tcpHost.toLower();
    PolicyHarness harness(configuration);
    harness.update();
    QVERIFY(harness.worker());
    QCOMPARE(harness.worker()->type(), GPSType::automatic);
    QCOMPARE(harness.worker()->capturedConfig().preferred.family, GPSType::ublox);
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 115200u);
    // A detected family that never finishes configuring cannot replace the working one.
    harness.worker()->detected(GPSType::trimble);
    emit harness.worker()->receiverReady({}, 38400);
    harness.receiver.disconnectReceiver();
    harness.releaseRetired();
    QVERIFY(harness.receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().preferred.family, GPSType::ublox);
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 115200u);
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Protect);
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);
}

/// An automatic connection must not set up another receiver with the saved base's settings; the user may.
void GPSReceiverConnectionPolicyTest::_changedBase()
{
    auto configuration = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    useTcp(configuration);
    configuration.tcpHost = QStringLiteral("changed.test");
    const auto hash = QGCFileHelper::computeHash("tcp:changed.test:2101");
    const auto cleanup = qScopeGuard([&hash] {
        QSettings().remove(QStringLiteral("GPS/BaseReceiver/") + hash);
        QSettings().remove(QStringLiteral("GPS/Detection/Base/") + hash);
    });
    const auto connected = [](const PolicyHarness& harness, const QString& identity) {
        harness.worker()->detected(GPSType::ublox);
        harness.worker()->ready(identity, 115200);
    };
    const QString zed = QStringLiteral("ZED-F9P HPG 1.51");
    const QString neo = QStringLiteral("NEO-F9P HPGL1L5 1.40");
    {
        PolicyHarness harness(configuration);
        harness.update();
        QVERIFY(harness.worker());
        QCOMPARE(harness.worker()->capturedConfig().expected.family, GPSType::automatic);
        connected(harness, zed);
    }
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    harness.update();
    QVERIFY(harness.worker());
    QCOMPARE(harness.worker()->capturedConfig().expected.family, GPSType::ublox);
    QCOMPARE(harness.worker()->capturedConfig().expected.identity, zed);
    const QString changed = QStringLiteral("Found another receiver");
    harness.worker()->fail(GPSConnectionError::DifferentReceiver, changed);
    harness.releaseRetired();
    QCOMPARE(receiver.errorMessage(), changed);
    QVERIFY(!receiver.surveyDecisionRequired());
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!_retryPending(receiver));
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    // Connect accepts the receiver that is there, which is then the base to expect.
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().expected.family, GPSType::automatic);
    connected(harness, neo);
    QVERIFY(receiver.errorMessage().isEmpty());
    receiver.disconnectReceiver();
    harness.releaseRetired();
    PolicyHarness restarted(configuration);
    restarted.update();
    QVERIFY(restarted.worker());
    QCOMPARE(restarted.worker()->capturedConfig().expected.identity, neo);
}

void GPSReceiverConnectionPolicyTest::_expiredDetectionHistory()
{
    auto configuration = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    useTcp(configuration);
    configuration.autoConnect = false;
    configuration.tcpHost = QStringLiteral("expire.test");
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    const auto key = GPSReceiverMemory(QStringLiteral("tcp:expire.test:2101"), false).detectionKey();
    const auto cleanup = qScopeGuard([&key] { QSettings().remove(key); });
    const auto success = [&] {
        QVERIFY(receiver.connectReceiver());
        harness.worker()->detected(GPSType::ublox);
        harness.worker()->ready({}, 115200);
        receiver.disconnectReceiver();
        harness.releaseRetired();
    };
    const auto fail = [&](GPSConnectionError error, const QString& log) {
        QVERIFY(receiver.connectReceiver());
        QCOMPARE(harness.worker()->capturedConfig().preferred.family, GPSType::ublox);
        _failSession(harness.worker(), error, log);
        harness.releaseRetired();
    };
    const auto miss = [&] { fail(GPSConnectionError::DetectionFailed, QStringLiteral("detection failed")); };
    success();
    miss();
    miss();
    // A fresh connection resets misses. Opening a port and applying a configuration are separate from detection.
    success();
    fail(GPSConnectionError::OpenFailed, QStringLiteral("Failed to open"));
    fail(GPSConnectionError::ConfigFailed, QStringLiteral("did not accept configuration"));
    miss();
    miss();
    miss();
    QVERIFY(!QSettings().contains(key));
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 0u);
}

void GPSReceiverConnectionPolicyTest::_refusedConsentPausesRetries()
{
    auto configuration = receiverConfiguration(gpsReceiverManufacturerForType(GPSType::quectel));
    useTcp(configuration);
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    // Only the user can allow the change, and automatic attempts never pass that on.
    _failSession(harness.worker(), GPSConnectionError::ConsentRequired, QStringLiteral("did not accept configuration"), QStringLiteral("LG290P role mismatch"));
    QVERIFY2(receiver.errorMessage().contains(QStringLiteral("connect manually and allow flash save and restart")), qPrintable(receiver.errorMessage()));
    QVERIFY(!receiver.surveyDecisionRequired());
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!_retryPending(receiver));
    QVERIFY(harness.scheduler.advanceBy(std::chrono::minutes(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);

    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.connectReceiver());
    QVERIFY(harness.worker()->capturedConfig().allowPersistentChanges);
}

void GPSReceiverConnectionPolicyTest::_retainedSurveyPausesRetries()
{
    auto configuration = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    useTcp(configuration);
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    QVERIFY(!receiver.replaceSurvey());
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    harness.worker()->detected(GPSType::ublox);
    const QString detail = QStringLiteral("Survey running");
    harness.worker()->fail(GPSConnectionError::ConsentRequired, detail);
    QCOMPARE(receiver.errorMessage(), detail);
    QVERIFY(receiver.surveyDecisionRequired());
    QCOMPARE(receiver.statusText(), GPSReceiver::tr("Connection paused. Review the existing survey."));
    QVERIFY(!receiver.surveyIdentityUnverified());
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!_retryPending(receiver));
    QVERIFY(receiver.diagnostics().failures.isEmpty());
    receiver.retryNow();
    QVERIFY(receiver.surveyDecisionRequired());
    QVERIFY(harness.scheduler.advanceBy(std::chrono::minutes(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);

    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.replaceSurvey());
    QVERIFY(!receiver.surveyDecisionRequired());
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Replace);
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);
    harness.worker()->detected(GPSType::ublox);
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 3);
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Protect);
    harness.worker()->detected(GPSType::ublox);
    harness.worker()->fail(GPSConnectionError::ConsentRequired, detail);
    QVERIFY(receiver.surveyDecisionRequired());
    QCOMPARE(receiver.diagnostics().failures.size(), 1);
    receiver.clearConnectionHistory();
    QVERIFY(receiver.diagnostics().failures.isEmpty());
    QVERIFY(receiver.surveyDecisionRequired());
    QCOMPARE(receiver.errorMessage(), detail);
    QVERIFY(receiver.connectionReport().startsWith(GPSReceiver::tr("Survey decision pending")));
    QVERIFY(!receiver.reconnecting());
    QCOMPARE(receiver.diagnostics().retrySeconds, -1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::minutes(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 3);
    QVERIFY(receiver.surveyDecisionRequired());

    configuration.tcpHost = QStringLiteral("different.test");
    receiver.setConfiguration(configuration);
    QVERIFY(!receiver.surveyDecisionRequired());
    QVERIFY(!receiver.continueSurvey());
    QVERIFY(!receiver.replaceSurvey());
    QCOMPARE(harness.attempts(), 3);
}

void GPSReceiverConnectionPolicyTest::_connectionDiagnostics()
{
    auto configuration = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    useTcp(configuration);
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    harness.update();
    QCOMPARE(receiver.diagnostics().attempts, 1);
    QCOMPARE(receiver.diagnostics().detectionMs, -1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(250)));
    harness.worker()->opened();
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1234)));
    harness.update();
    QCOMPARE(receiver.diagnostics().detectionMs, 1234);
    QCOMPARE(receiver.diagnostics().configurationMs, -1);
    harness.worker()->detected(GPSType::ublox);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(456)));
    harness.update();
    QCOMPARE(receiver.diagnostics().configurationMs, 456);
    QCOMPARE(receiver.diagnostics().uptimeSeconds, -1);
    harness.worker()->ready();
    QCOMPARE(receiver.diagnostics().uptimeSeconds, 0);
    QSignalSpy changes(&receiver, &GPSReceiver::diagnosticsChanged);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(2999)));
    harness.update();
    harness.update();
    QCOMPARE(changes.size(), 1);
    QCOMPARE(receiver.diagnostics().detectionMs, 1234);
    QCOMPARE(receiver.diagnostics().configurationMs, 456);
    QCOMPARE(receiver.diagnostics().uptimeSeconds, 2);
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, -1);

    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QCOMPARE(receiver.diagnostics().uptimeSeconds, -1);
    QCOMPARE(receiver.diagnostics().interruptions, 1);
    QCOMPARE(receiver.diagnostics().failures.size(), 1);
    QCOMPARE(receiver.diagnostics().retrySeconds, 1);
    receiver.retryNow();
    QCOMPARE(receiver.diagnostics().attempts, 2);
    QCOMPARE(receiver.diagnostics().detectionMs, -1);
    QCOMPARE(receiver.diagnostics().configurationMs, -1);
    QCOMPARE(receiver.diagnostics().retrySeconds, -1);
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Protect);
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);
    harness.worker()->ready();
    receiver.disconnectReceiver();
    QCOMPARE(receiver.diagnostics().interruptions, 1);
    QCOMPARE(receiver.diagnostics().failures.size(), 1);
    configuration.tcpHost = QStringLiteral("other.test");
    receiver.setConfiguration(configuration);
    QCOMPARE(receiver.diagnostics().attempts, 0);
    QVERIFY(receiver.diagnostics().failures.isEmpty());
}

void GPSReceiverConnectionPolicyTest::_switchReceiverClearsDiagnostics()
{
    auto configuration = tcpConfiguration();
    PolicyHarness harness(configuration);
    auto& receiver = harness.receiver;
    harness.update();
    for (int attempt = 0; attempt < 3; ++attempt) {
        _failSession(harness.worker(), GPSConnectionError::OpenFailed);
        receiver.retryNow();
    }
    QVERIFY(receiver.diagnostics().unstable);
    QVERIFY(!receiver.diagnostics().guidance.isEmpty());
    const auto report = receiver.connectionReport();
    QVERIFY(report.contains(GPSReceiver::tr("Unstable connection")));
    QVERIFY(report.contains(GPSReceiver::tr("Open failed")));

    // A saved endpoint change takes effect on the next connection.
    configuration.tcpHost = QStringLiteral("other.test");
    receiver.setConfiguration(configuration);
    QCOMPARE(receiver.connectionReport(), report);
    receiver.disconnectReceiver();
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("other.test:2101"));
    QCOMPARE(receiver.diagnostics().attempts, 1);
    QVERIFY(!receiver.diagnostics().unstable);
    QVERIFY(receiver.diagnostics().guidance.isEmpty());
    QVERIFY(receiver.diagnostics().failures.isEmpty());
    const auto freshReport = receiver.connectionReport();
    QVERIFY(!freshReport.contains(GPSReceiver::tr("Unstable connection")));
    QVERIFY(!freshReport.contains(GPSReceiver::tr("Open failed")));
}

void GPSReceiverConnectionPolicyTest::_retryNow()
{
    PolicyHarness harness(tcpConfiguration());
    auto& receiver = harness.receiver;
    harness.update();
    receiver.retryNow();
    QCOMPARE(harness.attempts(), 1);
    for (const int seconds : {1, 2, 4, 8, 16, 30, 30}) {
        _failSession(harness.worker(), GPSConnectionError::OpenFailed);
        QCOMPARE(receiver.diagnostics().retrySeconds, seconds);
        if (seconds > 1) {
            QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1001)));
            harness.update();
            QCOMPARE(receiver.diagnostics().retrySeconds, seconds - 1);
        }
        const auto attempts = harness.attempts();
        receiver.retryNow();
        QCOMPARE(harness.attempts(), attempts + 1);
        QCOMPARE(receiver.diagnostics().attempts, attempts + 1);
    }
    QCOMPARE(receiver.diagnostics().interruptions, 0);
    const auto failures = receiver.diagnostics().failures;
    QCOMPARE(failures.size(), 5);
    QVERIFY(failures.first().startsWith(QStringLiteral("Attempt 7 ")));
    QVERIFY(failures.last().startsWith(QStringLiteral("Attempt 3 ")));
    _failSession(harness.worker(), GPSConnectionError::OpenFailed);
    receiver.disconnectReceiver();
    receiver.retryNow();
    QCOMPARE(harness.attempts(), 8);
    QCOMPARE(receiver.diagnostics().retrySeconds, -1);
}

void GPSReceiverConnectionPolicyTest::_lostConnectionRetriesWithBackoff()
{
    PolicyHarness harness(tcpConfiguration());
    GPSReceiver& receiver = harness.receiver;
    const auto loseConnection = [&](GPSConnectionError error) {
        _failSession(harness.worker(), error);
        QVERIFY(!receiver.hasReceiver());
        QVERIFY(receiver.reconnecting());
        QVERIFY(_retryPending(receiver));
    };

    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("rtk.test:2101"));
    QCOMPARE(harness.worker()->type(), GPSType::passive);
    QCOMPARE(harness.worker()->capturedConfig().baudRate, GPSTransport::BRIDGE_BAUDRATE);
    harness.worker()->ready();
    QVERIFY(receiver.facts()->telemetryAvailable());
    QVERIFY(!receiver.reconnecting());

    // The lost session and the reconnect it starts are one receiver change.
    QSignalSpy changes(&receiver, &GPSReceiver::receiverChanged);
    loseConnection(GPSConnectionError::DeviceError);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver connection lost. Reconnecting automatically."));
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    // Flash-save consent is never reused by an automatic attempt.
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);

    loseConnection(GPSConnectionError::OpenFailed);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1999)));
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 3);
    harness.worker()->ready();
    QVERIFY(receiver.facts()->telemetryAvailable());
    QVERIFY(!receiver.reconnecting());

    // Reaching the receiver restarts the backoff.
    loseConnection(GPSConnectionError::DeviceError);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 4);

    receiver.disconnectReceiver();
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!_retryPending(receiver));
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(60)));
    harness.update();
    QCOMPARE(harness.attempts(), 4);
}

void GPSReceiverConnectionPolicyTest::_observerActsOnLoss_data()
{
    QTest::addColumn<bool>("positionRelease");
    QTest::addColumn<bool>("reconnect");
    QTest::newRow("status-reconnect") << false << true;
    QTest::newRow("status-disconnect") << false << false;
    QTest::newRow("position-reconnect") << true << true;
    QTest::newRow("position-disconnect") << true << false;
}

void GPSReceiverConnectionPolicyTest::_observerActsOnLoss()
{
    QFETCH(bool, positionRelease);
    QFETCH(bool, reconnect);
    ManualScheduler scheduler;
    PositionManager positions(nullptr, &scheduler);
    ScriptedGPSReceiver scripted(&scheduler, {.positions = &positions});
    GPSReceiver& receiver = scripted.receiver;
    receiver.setConfiguration(tcpConfiguration());
    QVERIFY(receiver.connectReceiver());
    scripted.workers.current()->ready();
    QObject observer;
    bool acted = false;
    const auto onLoss = [&] {
        acted = true;
        if (reconnect) {
            QVERIFY(receiver.connectReceiver());
        } else {
            receiver.disconnectReceiver();
        }
    };
    if (positionRelease) {
        connect(&positions, &PositionManager::selectionChanged, &observer, onLoss, Qt::SingleShotConnection);
    } else {
        connect(receiver.facts(), &FactGroup::telemetryAvailableChanged, &observer, onLoss, Qt::SingleShotConnection);
    }
    const auto loseConnection = [&] { _failSession(scripted.workers.current(), GPSConnectionError::DeviceError); };
    loseConnection();
    QVERIFY(acted);
    QCOMPARE(receiver.hasReceiver(), reconnect);
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!_retryPending(receiver));
    if (reconnect) {
        scripted.workers.current()->ready();
        loseConnection();
        QVERIFY(receiver.reconnecting());
    }
    receiver.shutdown();
}

void GPSReceiverConnectionPolicyTest::_observerReplacesDuringReport_data()
{
    QTest::addColumn<QByteArray>("fact");
    for (const char* name : {"fixType", "jammingState", "currentDuration", "valid", "numSatellites", "targetDuration", "targetAccuracy"}) {
        QTest::newRow(name) << QByteArray(name);
    }
}

void GPSReceiverConnectionPolicyTest::_observerReplacesDuringReport()
{
    QFETCH(QByteArray, fact);
    auto configuration = receiverConfiguration();
    useTcp(configuration);
    PolicyHarness harness(configuration);
    GPSReceiver& receiver = harness.receiver;
    GPSReceiverFactGroup& facts = *receiver.facts();
    QVERIFY(receiver.connectReceiver());
    const bool configuring = fact == "targetDuration" || fact == "targetAccuracy";
    if (!configuring) {
        harness.worker()->ready();
    }
    Fact* const observed = facts.getFact(QString::fromLatin1(fact));
    QVERIFY(observed);
    QObject observer;
    connect(
        observed, &Fact::rawValueChanged, &observer,
        [&] {
            receiver.disconnectReceiver();
            QVERIFY(receiver.connectReceiver());
        },
        Qt::SingleShotConnection);

    if (configuring) {
        harness.worker()->ready();
    } else if (fact == "currentDuration" || fact == "valid") {
        harness.worker()->survey(
            {.position = {.latitudeDegrees = 47, .longitudeDegrees = 8, .altitudeMeters = 500}, .meanAccuracyMeters = 1.0, .duration = std::chrono::seconds(60), .valid = true});
    } else if (fact == "numSatellites") {
        harness.worker()->satellites({.inView = 12, .used = 9});
    } else {
        auto report = fixReport(GPSFixQuality::Fix3D);
        report.navigation.latitudeDegrees = 47;
        report.navigation.longitudeDegrees = 8;
        report.navigation.horizontalAccuracyMeters = 1;
        report.integrity.jamming.state = GPSIntegrityReport::JammingState::Warning;
        report.integrity.spoofing.state = GPSIntegrityReport::SpoofingState::Indicated;
        report.integrity.outputOverflowUs = 100;
        harness.worker()->position(report);
    }
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(solution(facts), Solution{});
    QVERIFY(!facts.telemetryAvailable());
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 0);
    QVERIFY(qIsNaN(facts.targetAccuracy()->rawValue().toDouble()));
    QVERIFY(!facts.valid()->rawValue().toBool());
    QVERIFY(!facts.canSaveCurrentBasePosition());
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(!receiver.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation));
}

void GPSReceiverConnectionPolicyTest::_observerReplacesReadyReceiver()
{
    ManualScheduler scheduler;
    PositionManager positions(nullptr, &scheduler);
    ScriptedGPSReceiver scripted(&scheduler, {.positions = &positions});
    GPSReceiver& receiver = scripted.receiver;
    receiver.setConfiguration(tcpConfiguration());
    QVERIFY(receiver.connectReceiver());
    connect(
        receiver.facts(), &FactGroup::telemetryAvailableChanged, &receiver,
        [&] {
            receiver.disconnectReceiver();
            QVERIFY(receiver.connectReceiver());
        },
        Qt::SingleShotConnection);
    scripted.workers.current()->ready();
    QCOMPARE(scripted.workers.count(), 2);
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::None);
    scripted.workers.current()->ready();
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::Receiver);
    receiver.shutdown();
}

void GPSReceiverConnectionPolicyTest::_observerConnectsDuringShutdown()
{
    PolicyHarness harness(tcpConfiguration());
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(receiver.connectReceiver());
    harness.worker()->ready();
    bool refused = false;
    connect(&receiver, &GPSReceiver::statusTextChanged, &receiver, [&] { refused = !receiver.connectReceiver(); }, Qt::SingleShotConnection);
    receiver.shutdown();
    QVERIFY(refused);
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(!harness.worker());
    QVERIFY(receiver.connectReceiver());
}

void GPSReceiverConnectionPolicyTest::_labelsFollowLostSessionOnce()
{
    PolicyHarness harness(tcpConfiguration());
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(receiver.connectReceiver());
    harness.worker()->ready();
    harness.worker()->position(fixReport(GPSFixQuality::Fix3D));
    QStringList statuses;
    QStringList summaries;
    QObject observer;
    const auto checkState = [&] {
        QVERIFY(!receiver.hasReceiver());
        QVERIFY(receiver.reconnecting());
        QVERIFY(!receiver.facts()->telemetryAvailable());
    };
    connect(&receiver, &GPSReceiver::statusTextChanged, &observer, [&] {
        checkState();
        statuses.append(receiver.statusText());
    });
    connect(&receiver, &GPSReceiver::summaryLabelChanged, &observer, [&] {
        checkState();
        summaries.append(receiver.summaryLabel());
    });
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QCOMPARE(statuses, QStringList{GPSReceiver::tr("Retrying in %1 s").arg(1)});
    QCOMPARE(summaries, QStringList{QString()});
}

void GPSReceiverConnectionPolicyTest::_connectConfiguredValidationErrors_data()
{
    QTest::addColumn<QString>("reason");
    for (const auto* reason : {"unknown-manufacturer", "already-connected", "tcp-host", "tcp-port", "udp-port", "base-over-udp"}) {
        QTest::newRow(reason) << QString::fromLatin1(reason);
    }
#ifndef QGC_NO_SERIAL_LINK
    for (const auto* reason : {"serial-empty", "serial-missing", "serial-bootloader", "invalid-baud"}) {
        QTest::newRow(reason) << QString::fromLatin1(reason);
    }
#endif
}

void GPSReceiverConnectionPolicyTest::_connectConfiguredValidationErrors()
{
    QFETCH(QString, reason);
    auto configuration = receiverConfiguration();
    useTcp(configuration);
    configuration.autoConnect = false;
    if (reason == QStringLiteral("unknown-manufacturer")) {
        configuration.baseReceiverManufacturer = 99;
    } else if (reason == QStringLiteral("tcp-host")) {
        configuration.tcpHost.clear();
    } else if (reason == QStringLiteral("tcp-port")) {
        configuration.tcpPort = 0;
    } else if (reason == QStringLiteral("udp-port")) {
        configuration.receiverRole = RTKSettings::Passive;
        configuration.connectionType = RTKSettings::Udp;
        configuration.udpPort = 0;
    } else if (reason == QStringLiteral("base-over-udp")) {
        configuration.connectionType = RTKSettings::Udp;
        configuration.udpPort = 14401;
    }
#ifdef QGC_NO_SERIAL_LINK
    PolicyHarness harness(configuration);
#else
    QList<SerialPortManager::Port> inventory{rtkPort()};
    if (reason.startsWith(QStringLiteral("serial-")) || reason == QStringLiteral("invalid-baud")) {
        configuration = GPSTest::serialConfiguration(gpsReceiverManufacturerForType(GPSType::ublox), QStringLiteral("/test/rtk"), 115200);
        configuration.autoConnect = false;
    }
    if (reason == QStringLiteral("serial-empty")) {
        configuration.serialDevice.clear();
    } else if (reason == QStringLiteral("serial-missing")) {
        inventory.clear();
    } else if (reason == QStringLiteral("serial-bootloader")) {
        inventory.first().bootloader = true;
    } else if (reason == QStringLiteral("invalid-baud")) {
        configuration.serialBaudRate = 1000;
    }
    PolicyHarness harness(configuration, inventory);
#endif
    if (reason == QStringLiteral("already-connected")) {
        QVERIFY(harness.receiver.connectReceiver());
    }
    const qsizetype attempts = harness.attempts();

    QVERIFY(!harness.receiver.connectReceiver());
    QVERIFY(!harness.receiver.errorMessage().isEmpty());
    QCOMPARE(harness.attempts(), attempts);
}

void GPSReceiverConnectionPolicyTest::_configurationChangeCancelsRetry_data()
{
    QTest::addColumn<QString>("change");
    QTest::newRow("connection") << QStringLiteral("connection");
    QTest::newRow("auto-connect-off") << QStringLiteral("auto-connect-off");
}

void GPSReceiverConnectionPolicyTest::_configurationChangeCancelsRetry()
{
    QFETCH(QString, change);
    auto configuration = tcpConfiguration();
    PolicyHarness harness(configuration);
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(receiver.connectReceiver());
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QVERIFY(receiver.reconnecting());
    QVERIFY(_retryPending(receiver));

    if (change == QStringLiteral("connection")) {
        ++configuration.tcpPort;
    } else {
        configuration.autoConnect = false;
    }
    QSignalSpy changes(&receiver, &GPSReceiver::receiverChanged);
    QSignalSpy errors(&receiver, &GPSReceiver::errorMessageChanged);
    receiver.setConfiguration(configuration);
    QCOMPARE(changes.size(), 1);
    QVERIFY(!receiver.reconnecting());
    // Nothing reconnects any more, so the message about it is withdrawn.
    QVERIFY(receiver.errorMessage().isEmpty());
    QCOMPARE(errors.size(), 1);
    QVERIFY(!_retryPending(receiver));
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(60)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);
}

void GPSReceiverConnectionPolicyTest::_sessionEndMessages_data()
{
    QTest::addColumn<GPSConnectionError>("error");
    QTest::addColumn<QString>("detail");
    QTest::addColumn<bool>("autoConnect");
    QTest::addColumn<QString>("log");
    QTest::addColumn<QString>("message");
    const QString lost = QStringLiteral("Receiver read failed");
    const QString broken = QStringLiteral("UBX checksum mismatch");
    const QString silent = QStringLiteral("No data received at 115200 baud");
    QTest::newRow("detection-retrying") << GPSConnectionError::DetectionFailed << silent << true << QStringLiteral("session ended")
                                        << GPSReceiver::tr("Receiver detection failed: %1. Reconnecting automatically.").arg(silent);
    QTest::newRow("detection") << GPSConnectionError::DetectionFailed << silent << false << QStringLiteral("detection failed")
                               << GPSReceiver::tr("Receiver detection failed: %1").arg(silent);
    QTest::newRow("lost-retrying") << GPSConnectionError::DeviceError << lost << true << QStringLiteral("session ended")
                                   << GPSReceiver::tr("Receiver connection lost: %1. Reconnecting automatically.").arg(lost);
    QTest::newRow("protocol-retrying") << GPSConnectionError::ProtocolError << broken << true << QStringLiteral("session ended")
                                       << GPSReceiver::tr("Receiver protocol error: %1. Reconnecting automatically.").arg(broken);
    QTest::newRow("lost") << GPSConnectionError::DeviceError << lost << false << QStringLiteral("GPS device error, connection lost")
                          << GPSReceiver::tr("Receiver connection lost: %1. Check the device and reconnect.").arg(lost);
    QTest::newRow("protocol") << GPSConnectionError::ProtocolError << broken << false << QStringLiteral("protocol error")
                              << GPSReceiver::tr("Receiver protocol error: %1. Check the receiver type and reconnect.").arg(broken);
    QTest::newRow("protocol-without-detail") << GPSConnectionError::ProtocolError << QString() << false << QStringLiteral("protocol error")
                                             << GPSReceiver::tr("Receiver protocol error. Check the receiver type and reconnect.");
}

void GPSReceiverConnectionPolicyTest::_sessionEndMessages()
{
    QFETCH(GPSConnectionError, error);
    QFETCH(QString, detail);
    QFETCH(bool, autoConnect);
    QFETCH(QString, log);
    QFETCH(QString, message);
    const bool detecting = error == GPSConnectionError::DetectionFailed;
    auto configuration = receiverConfiguration(detecting ? GPS_AUTOMATIC_MANUFACTURER : kPassiveManufacturer);
    useTcp(configuration);
    configuration.autoConnect = detecting && autoConnect;
    PolicyHarness harness(configuration);
    GPSReceiver& receiver = harness.receiver;
    harness.update();
    if (!configuration.autoConnect) {
        QCOMPARE(harness.attempts(), 0);
        QVERIFY(receiver.connectReceiver());
    }
    QVERIFY(harness.worker());
    if (!detecting) {
        harness.worker()->ready();
        // A change to automatic connection takes effect without interrupting the session.
        receiver.setConfiguration(tcpConfiguration(autoConnect));
    }
    QCOMPARE(receiver.facts()->telemetryAvailable(), !detecting);
    _failSession(harness.worker(), error, log, detail);
    QCOMPARE(receiver.errorMessage(), message);
    QCOMPARE(receiver.reconnecting(), autoConnect);
    QCOMPARE(_retryPending(receiver), autoConnect);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(60)));
    harness.update();
    QCOMPARE(harness.attempts(), autoConnect ? 2 : 1);
}

void GPSReceiverConnectionPolicyTest::_pollingTicksReceiver()
{
    PolicyHarness harness(tcpConfiguration());
    GPSReceiver& receiver = harness.receiver;
    bool suspended = true;
    int polls = 0;
    receiver.startConnectionPolling([&] {
        ++polls;
        return suspended;
    });
    QVERIFY(harness.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL));
    QCOMPARE(polls, 1);
    QCOMPARE(harness.attempts(), 0);

    suspended = false;
    QVERIFY(harness.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL - std::chrono::milliseconds(1)));
    QCOMPARE(harness.attempts(), 0);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(harness.attempts(), 1);

    // A later tick retries the lost connection.
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QVERIFY(harness.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL));
    QCOMPARE(harness.attempts(), 2);

    receiver.shutdown();
    const int pollsAtShutdown = polls;
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(60)));
    QCOMPARE(polls, pollsAtShutdown);
    QCOMPARE(harness.attempts(), 2);
}

#ifndef QGC_NO_SERIAL_LINK

void GPSReceiverConnectionPolicyTest::_observerDisconnectsDuringScan()
{
    PolicyHarness harness(savedSerialConfiguration(), {serialPort(QStringLiteral("/test/saved"))});
    QSignalSpy scans(&harness.receiver, &GPSReceiver::serialPortEntriesChanged);
    connect(&harness.receiver, &GPSReceiver::serialPortEntriesChanged, &harness.receiver, &GPSReceiver::disconnectReceiver, Qt::SingleShotConnection);
    harness.update();
    QCOMPARE(scans.size(), 1);
    QCOMPARE(harness.attempts(), 0);
    QVERIFY(!_retryPending(harness.receiver));
    QVERIFY(harness.receiver.connectReceiver());
}

void GPSReceiverConnectionPolicyTest::_serialDetectionHistory()
{
    auto port = rtkPort(QStringLiteral("/test/first-tty"));
    port.physicalDeviceId = QStringLiteral("1:2:serial-history");
    const auto key = QStringLiteral("GPS/Detection/Passive/") + QGCFileHelper::computeHash("usb:1:2:serial-history");
    const auto cleanup = qScopeGuard([&key] { QSettings().remove(key); });
    auto configuration = serialConfiguration(kPassiveManufacturer, port.systemLocation, 0);
    {
        PolicyHarness harness(configuration, {port});
        harness.update();
        QVERIFY(harness.worker());
        harness.worker()->ready({}, 38400);
    }
    port.systemLocation = QStringLiteral("/test/new-tty");
    configuration.serialDevice = port.systemLocation;
    PolicyHarness harness(configuration, {port});
    harness.update();
    QVERIFY(harness.worker());
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 38400u);
    QCOMPARE(harness.worker()->capturedConfig().baudRate, 0u);
    harness.receiver.disconnectReceiver();
    harness.releaseRetired();
    harness.receiver.setConfiguration(serialConfiguration(GPS_AUTOMATIC_MANUFACTURER, port.systemLocation, 0));
    QVERIFY(harness.receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 0u);
    harness.receiver.disconnectReceiver();
    harness.releaseRetired();
    port.physicalDeviceId = QStringLiteral("1:2:replacement");
    harness.serial.plug({port});
    harness.receiver.setConfiguration(configuration);
    QVERIFY(harness.receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().preferred.baud, 0u);
}

void GPSReceiverConnectionPolicyTest::_surveyUsbIdentity()
{
    for (const auto& id : {QString(), QStringLiteral("/sys/devices/usb3/3-1"), QStringLiteral("1:2:serial")}) {
        auto configuration = discoveryConfiguration();
        auto device = rtkPort();
        device.physicalDeviceId = id;
        configuration.serialDevice = device.systemLocation;
        PolicyHarness harness(configuration, {device});
        auto& receiver = harness.receiver;
        harness.update();
        QCOMPARE(harness.attempts(), 1);
        harness.worker()->fail(GPSConnectionError::ConsentRequired, QStringLiteral("Existing survey"));
        harness.releaseRetired();
        QVERIFY(receiver.surveyDecisionRequired());
        const bool unique = id == QStringLiteral("1:2:serial");
        QCOMPARE(receiver.surveyIdentityUnverified(), !unique);
        auto duplicate = rtkPort(QStringLiteral("/test/second"));
        duplicate.physicalDeviceId = id;
        harness.serial.plug({device, duplicate});
        QVERIFY(receiver.surveyIdentityUnverified());
        harness.serial.plug({device});
        QCOMPARE(receiver.surveyIdentityUnverified(), !unique);
        receiver.disconnectReceiver();
        QVERIFY(!receiver.surveyDecisionRequired());
        QVERIFY(!receiver.surveyIdentityUnverified());
        QVERIFY(receiver.errorMessage().isEmpty());
        QVERIFY(harness.scheduler.advanceBy(std::chrono::minutes(1)));
        harness.update();
        QCOMPARE(harness.attempts(), 1);
    }
}

void GPSReceiverConnectionPolicyTest::_surveyAfterUsbReconnect_data()
{
    QTest::addColumn<QString>("replacement");
    QTest::newRow("unplug") << QString();
    QTest::newRow("same-port-different-device") << QStringLiteral("second");
    QTest::newRow("identity-lost") << QStringLiteral("");
    QTest::newRow("swap-before-click") << QStringLiteral("not-scanned");
}

void GPSReceiverConnectionPolicyTest::_surveyAfterUsbReconnect()
{
    QFETCH(QString, replacement);
    auto configuration = discoveryConfiguration();
    auto device = rtkPort();
    device.physicalDeviceId = QStringLiteral("first");
    configuration.serialDevice = device.systemLocation;
    PolicyHarness harness(configuration, {device});
    auto& receiver = harness.receiver;
    QVERIFY(receiver.connectReceiver());
    harness.worker()->ready();
    harness.worker()->survey({.duration = std::chrono::seconds(900), .active = true});
    harness.serial.plug({});
    harness.releaseRetired();
    QVERIFY(receiver.reconnecting());
    harness.serial.plug({device});
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Protect);
    harness.worker()->fail(GPSConnectionError::ConsentRequired, QStringLiteral("Survey running"));
    harness.releaseRetired();
    QVERIFY(receiver.surveyDecisionRequired());
    harness.serial.plug({device});
    QVERIFY(receiver.surveyDecisionRequired());
    if (replacement == QStringLiteral("not-scanned")) {
        device.physicalDeviceId = replacement;
        harness.serial.listed = {device};
        QVERIFY(!receiver.replaceSurvey());
        QCOMPARE(harness.attempts(), 2);
    } else if (replacement.isNull()) {
        harness.serial.plug({});
    } else {
        device.physicalDeviceId = replacement;
        harness.serial.plug({device});
    }
    QVERIFY(!receiver.surveyDecisionRequired());
    harness.serial.plug({device});
    QVERIFY(!receiver.continueSurvey());
    QVERIFY(!receiver.replaceSurvey());
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.worker()->capturedConfig().surveyAction, GPSSurveyAction::Protect);
}

void GPSReceiverConnectionPolicyTest::_discoveryWaitsAndReconnects()
{
    auto configuration = discoveryConfiguration();
    PolicyHarness harness(configuration, {rtkPort()});
    GPSReceiver& receiver = harness.receiver;
    const auto loseConnection = [&](const QString& log) {
        _failSession(harness.worker(), GPSConnectionError::DeviceError, log);
        harness.releaseRetired();
    };

    harness.update();
    QCOMPARE(harness.attempts(), 0);
    QVERIFY(!receiver.reconnecting());
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(6)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    // Discovery detects the rate and never passes flash-save consent.
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("/test/rtk"));
    QCOMPARE(harness.worker()->capturedConfig().baudRate, 0U);
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);
    harness.update();
    QCOMPARE(harness.attempts(), 1);

    loseConnection(QStringLiteral("session ended"));
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver connection lost. Reconnecting automatically."));
    QVERIFY(_retryPending(receiver));
    QVERIFY(!receiver.reconnecting());

    QVERIFY(receiver.canDisconnect());
    QSignalSpy changes(&receiver, &GPSReceiver::receiverChanged);

    // A receiver unplugged while its retry waits is left to discovery.
    harness.serial.plug({});
    harness.update();
    QVERIFY(!_retryPending(receiver));
    QVERIFY(!receiver.canDisconnect());
    QCOMPARE(changes.size(), 1);
    QCOMPARE(harness.attempts(), 1);
    harness.serial.plug({rtkPort()});
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 2);

    // So is a connected receiver that is unplugged.
    harness.serial.plug({});
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver unplugged."));
    QVERIFY(!_retryPending(receiver));
    harness.releaseRetired();
    harness.serial.plug({rtkPort()});
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 3);

    // Turning the setting off keeps the connection, but nothing reconnects it.
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.hasReceiver());
    loseConnection(QStringLiteral("GPS device error, connection lost"));
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver connection lost. Check the device and reconnect."));
    QVERIFY(!_retryPending(receiver));
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 3);
}

void GPSReceiverConnectionPolicyTest::_recycledPort_data()
{
    QTest::addColumn<bool>("saved");
    QTest::newRow("discovery") << false;
    QTest::newRow("saved-base") << true;
}

void GPSReceiverConnectionPolicyTest::_recycledPort()
{
    QFETCH(bool, saved);
    auto port = rtkPort();
    auto configuration = discoveryConfiguration();
    if (saved) {
        configuration.serialDevice = port.systemLocation;
    }
    PolicyHarness harness(configuration, {port});
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    _failSession(harness.worker(), GPSConnectionError::OpenFailed);
    harness.releaseRetired();
    QVERIFY(_retryPending(harness.receiver));
    port.boardType = QGCSerialPortInfo::BoardTypePixhawk;
    harness.serial.plug({port});
    harness.receiver.retryNow();
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(!_retryPending(harness.receiver));
    QVERIFY(harness.ports.canReservePort(port.systemLocation));
    if (saved) {
        QVERIFY(harness.receiver.errorMessage().contains(QStringLiteral("saved GPS port")));
    } else {
        harness.serial.plug({rtkPort(QStringLiteral("/test/new"))});
        QVERIFY(harness.discover());
        QCOMPARE(harness.receiver.activeEndpoint(), QStringLiteral("/test/new"));
    }
}

void GPSReceiverConnectionPolicyTest::_savedReceiverReplacesDiscovery_data()
{
    QTest::addColumn<int>("connection");
    QTest::addColumn<QString>("device");
    QTest::addColumn<QString>("endpoint");
    QTest::newRow("nothing-saved") << static_cast<int>(RTKSettings::Serial) << QString() << QStringLiteral("/test/known");
    // Generic USB serial adapters are never identified as receivers, so they connect only when selected.
    QTest::newRow("serial") << static_cast<int>(RTKSettings::Serial) << QStringLiteral("/test/ch340") << QStringLiteral("/test/ch340");
    QTest::newRow("tcp") << static_cast<int>(RTKSettings::Tcp) << QString() << QStringLiteral("rtk.test:2101");
}

void GPSReceiverConnectionPolicyTest::_savedReceiverReplacesDiscovery()
{
    QFETCH(int, connection);
    QFETCH(QString, device);
    QFETCH(QString, endpoint);
    // Quectel receivers often sit behind generic USB serial adapters; the saved base mode is one it supports.
    auto configuration = GPSTest::serialConfiguration(gpsReceiverManufacturerForType(GPSType::quectel), device, 115200);
    configuration.connectionType = static_cast<RTKSettings::ConnectionType>(connection);
    configuration.tcpHost = QStringLiteral("rtk.test");
    configuration.tcpPort = 2101;
    const QList<SerialPortManager::Port> inventory{serialPort(QStringLiteral("/test/ch340")), serialPort(QStringLiteral("/test/ftdi")), rtkPort(QStringLiteral("/test/known"))};
    PolicyHarness harness(configuration, inventory);

    QVERIFY(harness.discover());
    QVERIFY2(harness.receiver.errorMessage().isEmpty(), qPrintable(harness.receiver.errorMessage()));
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(harness.receiver.activeEndpoint(), endpoint);
    QCOMPARE(harness.worker()->type(), GPSType::quectel);
    for (const auto& port : inventory) {
        QCOMPARE(harness.ports.canReservePort(port.systemLocation), port.systemLocation != endpoint);
        QCOMPARE(harness.ports.reservationOwner(port.systemLocation), (port.systemLocation == endpoint) ? QStringLiteral("the GPS receiver") : QString());
    }
}

void GPSReceiverConnectionPolicyTest::_discoveryReplacesClearedReceiver()
{
    const auto port = rtkPort();
    auto configuration = discoveryConfiguration();
    configuration.serialDevice = port.systemLocation;
    PolicyHarness harness(configuration, {port});
    QVERIFY(harness.discover());
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    harness.releaseRetired();
    QVERIFY(harness.receiver.reconnecting());

    // Turned off during a retry, the saved receiver is no longer the one to connect.
    configuration.autoConnect = false;
    harness.receiver.setConfiguration(configuration);
    configuration.serialDevice.clear();
    harness.receiver.setConfiguration(configuration);
    configuration.autoConnect = true;
    harness.receiver.setConfiguration(configuration);
    QVERIFY(harness.discover());
    QVERIFY2(harness.receiver.errorMessage().isEmpty(), qPrintable(harness.receiver.errorMessage()));
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(harness.receiver.activeEndpoint(), port.systemLocation);
}

void GPSReceiverConnectionPolicyTest::_excludedPorts_data()
{
    QTest::addColumn<QString>("reason");
    for (const auto* reason : {"bootloader", "busy", "passive-role", "other-board"}) {
        QTest::newRow(reason) << QString::fromLatin1(reason);
    }
}

void GPSReceiverConnectionPolicyTest::_excludedPorts()
{
    QFETCH(QString, reason);
    auto configuration = discoveryConfiguration();
    if (reason == QStringLiteral("passive-role")) {
        configuration.receiverRole = RTKSettings::Passive;
    }
    SerialPortManager::Port port = rtkPort();
    port.bootloader = reason == QStringLiteral("bootloader");
    if (reason == QStringLiteral("other-board")) {
        port.boardType = QGCSerialPortInfo::BoardTypePixhawk;
    }
    PolicyHarness harness(configuration, {port});
    (void) harness.ports.availablePorts();
    SerialPortManager::ReservationPtr reservation;
    if (reason == QStringLiteral("busy")) {
        reservation = harness.ports.reservePort(port.systemLocation);
    }
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 0);
}

void GPSReceiverConnectionPolicyTest::_retryBacksOffAndRespectsReservations()
{
    PolicyHarness harness(discoveryConfiguration(), {rtkPort()});
    const auto failAttempt = [&] {
        _failSession(harness.worker(), GPSConnectionError::OpenFailed);
        harness.releaseRetired();
        QVERIFY(!harness.receiver.hasReceiver());
        QVERIFY(_retryPending(harness.receiver));
    };
    const auto retriesAfter = [&](std::chrono::milliseconds delay) {
        const qsizetype attempts = harness.attempts();
        QVERIFY(harness.scheduler.advanceBy(delay - std::chrono::milliseconds(1)));
        harness.update();
        QCOMPARE(harness.attempts(), attempts);
        QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1)));
        harness.update();
        QCOMPARE(harness.attempts(), attempts + 1);
    };

    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    failAttempt();
    retriesAfter(std::chrono::seconds(1));
    failAttempt();

    // A port another connection holds is skipped until it is free, without advancing the backoff.
    auto claim = harness.ports.reservePort(QStringLiteral("/test/rtk"));
    QVERIFY(claim);
    QCOMPARE(harness.receiver.diagnostics().retrySeconds, 2);
    harness.receiver.retryNow();
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(harness.receiver.diagnostics().retrySeconds, 0);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(2)));
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    claim.reset();
    harness.update();
    QCOMPARE(harness.attempts(), 3);
    for (const auto delay : {std::chrono::seconds(4), std::chrono::seconds(8), std::chrono::seconds(16), std::chrono::seconds(30), std::chrono::seconds(30)}) {
        failAttempt();
        retriesAfter(delay);
    }
    failAttempt();

    auto configuration = discoveryConfiguration();
    configuration.receiverRole = RTKSettings::Passive;
    QCOMPARE(harness.receiver.errorMessage(), GPSReceiver::tr("Failed to open the receiver. Reconnecting automatically."));
    harness.receiver.setConfiguration(configuration);
    QVERIFY(!_retryPending(harness.receiver));
    // Nothing reconnects any more, so the message about it is withdrawn.
    QVERIFY(harness.receiver.errorMessage().isEmpty());
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(30)));
    const qsizetype attempts = harness.attempts();
    harness.update();
    QCOMPARE(harness.attempts(), attempts);
}

void GPSReceiverConnectionPolicyTest::_compositeReceiverSelection_data()
{
    QTest::addColumn<QString>("scenario");
    QTest::addColumn<bool>("connectSecond");
    QTest::newRow("busy-primary-blocks-duplicate") << QStringLiteral("duplicate") << false;
    QTest::newRow("nmea-interface-remains-eligible") << QStringLiteral("nmea-label") << true;
    QTest::newRow("mavlink-sibling") << QStringLiteral("mavlink-sibling") << true;
    QTest::newRow("bootloader-sibling") << QStringLiteral("bootloader") << true;
    QTest::newRow("unknown-identities") << QStringLiteral("unknown") << true;
    QTest::newRow("distinct-devices") << QStringLiteral("distinct") << true;
}

void GPSReceiverConnectionPolicyTest::_compositeReceiverSelection()
{
    QFETCH(QString, scenario);
    QFETCH(bool, connectSecond);
    SerialPortManager::Port first = rtkPort(QStringLiteral("/test/receiver-first"));
    first.physicalDeviceId = QStringLiteral("1:2:serial");
    SerialPortManager::Port second = first;
    second.systemLocation = QStringLiteral("/test/receiver-second");
    second.portName = QStringLiteral("receiver-second");
    if (scenario == QStringLiteral("nmea-label")) {
        second.description = QStringLiteral("NMEA interface");
    } else if (scenario == QStringLiteral("mavlink-sibling")) {
        first.boardType = QGCSerialPortInfo::BoardTypePixhawk;
    } else if (scenario == QStringLiteral("bootloader")) {
        first.bootloader = true;
    } else if (scenario == QStringLiteral("unknown")) {
        first.physicalDeviceId.clear();
        second.physicalDeviceId.clear();
    } else if (scenario == QStringLiteral("distinct")) {
        second.physicalDeviceId = QStringLiteral("1:2:other");
    }
    PolicyHarness harness(discoveryConfiguration(), {first, second});
    auto claim = harness.ports.reservePort(first.systemLocation);
    QVERIFY(claim);
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), connectSecond ? 1 : 0);
    if (connectSecond) {
        QCOMPARE(harness.receiver.activeEndpoint(), second.systemLocation);
    }
}

void GPSReceiverConnectionPolicyTest::_disconnectPausesAutomaticConnection()
{
    auto configuration = discoveryConfiguration();
    PolicyHarness harness(configuration, {rtkPort()});
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);

    receiver.disconnectReceiver();
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(receiver.errorMessage().isEmpty());
    harness.releaseRetired();
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);

    // Turning the setting back on resumes discovery.
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    configuration.autoConnect = true;
    receiver.setConfiguration(configuration);
    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 2);

    // So does the user's Connect, after which a lost connection is reconnected again.
    receiver.disconnectReceiver();
    harness.releaseRetired();
    receiver.setConfiguration(tcpConfiguration());
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(60)));
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.attempts(), 3);
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QVERIFY(receiver.reconnecting());
}

void GPSReceiverConnectionPolicyTest::_savedSerialWaitsForReturningPort_data()
{
    QTest::addColumn<bool>("autoConnect");
    QTest::addColumn<uint>("baud");
    QTest::addColumn<QString>("device");
    QTest::addColumn<QString>("label");
    const QString saved = QStringLiteral("/test/saved");
    QTest::newRow("connect-automatically") << true << 4800U << saved << saved;
    QTest::newRow("manual-only") << false << 4800U << saved << saved;
    QTest::newRow("usb-port") << true << 4800U << QStringLiteral("/test/by-path/pci-0000:00:14.0-usb-0:2.4:1.0") << GPSReceiverSerialPorts::tr("USB port %1").arg("2.4");
    // Without a rate, the session of a passive receiver listens for it.
    QTest::newRow("listens-for-baud-rate") << true << 0U << saved << saved;
}

void GPSReceiverConnectionPolicyTest::_savedSerialWaitsForReturningPort()
{
    QFETCH(bool, autoConnect);
    QFETCH(uint, baud);
    QFETCH(QString, device);
    QFETCH(QString, label);
    const QList<SerialPortManager::Port> present{serialPort(QStringLiteral("/test/other")), serialPort(device)};
    auto configuration = savedSerialConfiguration(autoConnect);
    configuration.serialBaudRate = baud;
    configuration.serialDevice = device;
    PolicyHarness harness(configuration);
    GPSReceiver& receiver = harness.receiver;

    // At startup the absent receiver is waited for.
    harness.update();
    QCOMPARE(harness.attempts(), 0);
    QCOMPARE(receiver.reconnecting(), autoConnect);
    if (!autoConnect) {
        harness.serial.plug(present);
        harness.update();
        QCOMPARE(harness.attempts(), 0);
        QVERIFY(receiver.connectReceiver());
        harness.worker()->ready();
        harness.serial.plug({});
        QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver unplugged. Select a device and reconnect."));
        QVERIFY(!receiver.reconnecting());
        return;
    }
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Waiting for the receiver on %1.").arg(label));
    QCOMPARE(receiver.statusText(), GPSReceiver::tr("Waiting for USB receiver..."));
    harness.serial.plug(present);
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(receiver.activeEndpoint(), device);
    QVERIFY(harness.ports.isPortReserved(device));
    QVERIFY(!harness.ports.isPortReserved(QStringLiteral("/test/other")));
    QCOMPARE(harness.worker()->type(), GPSType::passive);
    QCOMPARE(harness.worker()->capturedConfig().baudRate, baud);
    QVERIFY(!harness.worker()->capturedConfig().allowPersistentChanges);
    harness.worker()->ready();
    QVERIFY(receiver.errorMessage().isEmpty());

    // Unplugged, it reconnects as soon as its port returns instead of after a backoff.
    const QString unplugged = GPSReceiver::tr("Receiver unplugged. Reconnecting when it is plugged back in.");
    harness.serial.plug({});
    QCOMPARE(receiver.errorMessage(), unplugged);
    QVERIFY(receiver.reconnecting());
    QCOMPARE(receiver.diagnostics().retrySeconds, -1);
    QCOMPARE(receiver.diagnostics().interruptions, 1);
    harness.releaseRetired();
    receiver.retryNow();
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(30)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(receiver.errorMessage(), unplugged);
    harness.serial.plug(present);
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(receiver.activeEndpoint(), device);

    // Turned off while the receiver is unplugged, nothing waits for it, and no message says so.
    harness.serial.plug({});
    QCOMPARE(receiver.errorMessage(), unplugged);
    receiver.setConfiguration(savedSerialConfiguration(false));
    QVERIFY(!receiver.reconnecting());
    QVERIFY(receiver.errorMessage().isEmpty());
}

void GPSReceiverConnectionPolicyTest::_savedStableNameFindsRepluggedPort_data()
{
    QTest::addColumn<bool>("scannedWhileUnplugged");
    QTest::newRow("unplugged-then-replugged") << true;
    // Both happen between two scans, so the stable name never leaves the list.
    QTest::newRow("replugged-between-scans") << false;
}

void GPSReceiverConnectionPolicyTest::_savedStableNameFindsRepluggedPort()
{
    QFETCH(bool, scannedWhileUnplugged);
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    const QString location = QStringLiteral("/test/usb/001/004");
    const QString replugged = QStringLiteral("/test/usb/001/009");
    auto configuration = savedSerialConfiguration();
    configuration.serialDevice = stableName;
    PolicyHarness harness(configuration, {usbPort(location, stableName)});
    GPSReceiver& receiver = harness.receiver;

    // The saved name finds the port, which the session opens and holds by its system location.
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(receiver.activeEndpoint(), location);
    QVERIFY(harness.ports.isPortReserved(location));
    harness.worker()->ready();

    // Replugged, the device has another system location. The session ends with the one it opened, and the saved name
    // finds the new one while the worker of the ended session still holds the old one.
    const QString unplugged = GPSReceiver::tr("Receiver unplugged. Reconnecting when it is plugged back in.");
    if (scannedWhileUnplugged) {
        harness.serial.plug({});
        QCOMPARE(receiver.errorMessage(), unplugged);
    }
    harness.serial.plug({usbPort(replugged, stableName)});
    QVERIFY(!receiver.hasReceiver());
    QCOMPARE(receiver.errorMessage(), unplugged);
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QCOMPARE(receiver.activeEndpoint(), replugged);
    QVERIFY(harness.ports.isPortReserved(replugged));
}

void GPSReceiverConnectionPolicyTest::_waitingMessageNamesPort_data()
{
    QTest::addColumn<bool>("listed");
    QTest::addColumn<QString>("message");
    // A listed port goes by its system location, as in the device picker, and never by its stable name.
    QTest::newRow("listed-in-bootloader") << true << GPSReceiver::tr("Waiting for the receiver on %1.").arg(QStringLiteral("/test/usb/001/004"));
    // Without its device a USB port on Android has no name that the user knows it by.
    QTest::newRow("usb-device-not-listed") << false << GPSReceiver::tr("Waiting for the receiver on USB.");
}

void GPSReceiverConnectionPolicyTest::_waitingMessageNamesPort()
{
    QFETCH(bool, listed);
    QFETCH(QString, message);
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    SerialPortManager::Port port = usbPort(QStringLiteral("/test/usb/001/004"), stableName);
    port.bootloader = true;
    auto configuration = savedSerialConfiguration();
    configuration.serialDevice = stableName;
    PolicyHarness harness(configuration, listed ? QList{port} : QList<SerialPortManager::Port>{});
    // As on Android, where QGC has no access to a USB port whose device is not attached.
    harness.ports._hasAccess = [](const QString&) { return false; };

    harness.update();
    QCOMPARE(harness.attempts(), 0);
    QCOMPARE(harness.receiver.errorMessage(), message);
}

void GPSReceiverConnectionPolicyTest::_userConnectAsksForAccess()
{
    const QString device = QStringLiteral("/test/saved");
    PolicyHarness harness(savedSerialConfiguration(), {serialPort(device)});
    GPSReceiver& receiver = harness.receiver;
    QStringList asked;
    harness.ports._requestAccess = [&asked](const QString& name) {
        asked.append(name);
        return true;
    };

    // Automatic connection opens the port without being told to, so it never asks the user again: neither at
    // startup nor when the receiver returns.
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    harness.worker()->ready();
    harness.serial.plug({});
    harness.releaseRetired();
    harness.serial.plug({serialPort(device)});
    harness.update();
    QCOMPARE(harness.attempts(), 2);
    QVERIFY(asked.isEmpty());

    // The user's Connect asks, and connects without waiting for the answer, which opening the port picks up.
    receiver.disconnectReceiver();
    harness.releaseRetired();
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(asked, QStringList{device});
    QCOMPARE(harness.attempts(), 3);

    // A Connect that is refused while a receiver is connected asks for nothing.
    QVERIFY(!receiver.connectReceiver());
    QCOMPARE(asked.size(), 1);
}

void GPSReceiverConnectionPolicyTest::_userConnectAsksForDeviceWithoutAccess()
{
    // Android lists a device that QGC may not open without its stable name, so the saved name finds no port, and the
    // automatic connection waits.
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    const QString location = QStringLiteral("/test/usb/001/004");
    auto configuration = savedSerialConfiguration();
    configuration.serialDevice = stableName;
    PolicyHarness harness(configuration, {serialPort(location)});
    GPSReceiver& receiver = harness.receiver;
    QStringList asked;
    harness.ports._requestAccess = [&asked](const QString& name) {
        asked.append(name);
        return true;
    };
    harness.update();
    QCOMPARE(harness.attempts(), 0);

    QVERIFY(!receiver.connectReceiver());
    QCOMPARE(asked, QStringList{stableName});
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Allow QGroundControl to open the receiver's USB device, then connect."));
    QCOMPARE(harness.attempts(), 0);

    // Allowed, the port has its stable name, and the automatic connection that waited for it connects.
    harness.serial.plug({usbPort(location, stableName)});
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QCOMPARE(receiver.activeEndpoint(), location);
}

void GPSReceiverConnectionPolicyTest::_otherNameOfPortKeepsReconnecting()
{
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    const QString location = QStringLiteral("/test/usb/001/004");
    auto configuration = savedSerialConfiguration();
    configuration.serialDevice = location;
    PolicyHarness harness(configuration, {usbPort(location, stableName)});
    GPSReceiver& receiver = harness.receiver;
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    harness.worker()->ready();

    // The settings store the stable name of the port once the receiver is connected on it. That is the same
    // connection, unlike another port, which _configurationChangeCancelsRetry covers.
    configuration.serialDevice = stableName;
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.hasReceiver());
    QCOMPARE(harness.attempts(), 1);
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    QVERIFY(receiver.reconnecting());
    QVERIFY(_retryPending(receiver));
}

void GPSReceiverConnectionPolicyTest::_retryOfListedPortBacksOff()
{
    PolicyHarness harness(savedSerialConfiguration(), {serialPort(QStringLiteral("/test/saved"))});
    GPSReceiver& receiver = harness.receiver;
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    harness.worker()->ready();
    _failSession(harness.worker(), GPSConnectionError::DeviceError);
    harness.releaseRetired();

    // The device never left, so a port another program holds is not a returning port and waits out the backoff.
    auto claim = harness.ports.reservePort(QStringLiteral("/test/saved"));
    QVERIFY(claim);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::seconds(1)));
    harness.update();
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("The selected serial device is already in use."));
    QVERIFY(receiver.reconnecting());
    claim.reset();
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1999)));
    harness.update();
    QCOMPARE(harness.attempts(), 1);
    QVERIFY(harness.scheduler.advanceBy(std::chrono::milliseconds(1)));
    harness.update();
    QCOMPARE(harness.attempts(), 2);
}

void GPSReceiverConnectionPolicyTest::_discoveryPassesOverReceiverWithoutAccess_data()
{
    QTest::addColumn<bool>("otherAllowedAtStart");
    QTest::newRow("other-receiver-allowed-before-discovery") << true;
    QTest::newRow("other-receiver-allowed-during-an-attempt") << false;
}

void GPSReceiverConnectionPolicyTest::_discoveryPassesOverReceiverWithoutAccess()
{
    QFETCH(bool, otherAllowedAtStart);
    const SerialPortManager::Port first = rtkPort(QStringLiteral("/test/receiver-first"));
    const SerialPortManager::Port other = rtkPort(QStringLiteral("/test/receiver-other"));
    PolicyHarness harness(discoveryConfiguration(), {first, other});
    bool otherAllowed = otherAllowedAtStart;
    harness.ports._hasAccess = [&otherAllowed, &other](const QString& name) { return otherAllowed && name == other.systemLocation; };

    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    if (!otherAllowedAtStart) {
        // With no receiver allowed the first one listed is tried, and opening it asks the user. They allow the
        // other one, and the attempt runs out.
        QCOMPARE(harness.receiver.activeEndpoint(), first.systemLocation);
        otherAllowed = true;
        _failSession(harness.worker(), GPSConnectionError::OpenFailed);
        harness.releaseRetired();
        QVERIFY(harness.discover());
        QCOMPARE(harness.attempts(), 2);
    }
    QCOMPARE(harness.receiver.activeEndpoint(), other.systemLocation);
}

void GPSReceiverConnectionPolicyTest::_discoveryUsesSavedManufacturer_data()
{
    QTest::addColumn<int>("manufacturer");
    QTest::addColumn<QString>("boardName");
    QTest::addColumn<int>("type");
    QTest::addColumn<bool>("consentRefused");
    // The USB identity only admits the port; its name never chooses or replaces the saved family.
    QTest::newRow("automatic-generic-name") << GPS_AUTOMATIC_MANUFACTURER << QStringLiteral("CP2102 USB to UART") << static_cast<int>(GPSType::automatic) << true;
    QTest::newRow("automatic-named") << GPS_AUTOMATIC_MANUFACTURER << QStringLiteral("u-blox GNSS receiver") << static_cast<int>(GPSType::automatic) << true;
    // Quectel saved, a u-blox receiver attached: the identity check fails, and flash consent would not help.
    QTest::newRow("quectel-on-ublox") << gpsReceiverManufacturerForType(GPSType::quectel) << QStringLiteral("u-blox GNSS receiver") << static_cast<int>(GPSType::quectel) << false;
    QTest::newRow("quectel-generic-name") << gpsReceiverManufacturerForType(GPSType::quectel) << QStringLiteral("CP2102 USB to UART") << static_cast<int>(GPSType::quectel) << true;
}

void GPSReceiverConnectionPolicyTest::_discoveryUsesSavedManufacturer()
{
    QFETCH(int, manufacturer);
    QFETCH(QString, boardName);
    QFETCH(int, type);
    QFETCH(bool, consentRefused);
    SerialPortManager::Port port = rtkPort();
    port.boardName = boardName;
    auto configuration = discoveryConfiguration();
    configuration.baseReceiverManufacturer = manufacturer;
    PolicyHarness harness(configuration, {port});
    GPSReceiver& receiver = harness.receiver;

    QVERIFY(harness.discover());
    QCOMPARE(harness.attempts(), 1);
    auto* worker = harness.worker();
    QCOMPARE(static_cast<int>(worker->type()), type);
    QCOMPARE(worker->capturedConfig().baudRate, 0U);
    QVERIFY(!worker->capturedConfig().allowPersistentChanges);
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("/test/rtk"));
    if (manufacturer == GPS_AUTOMATIC_MANUFACTURER) {
        worker->detected(GPSType::quectel);
        QCOMPARE(receiver.detectedReceiver(), QStringLiteral("Quectel"));
    }

    // Only a receiver that asked for flash-save consent, which discovery never passes, gets advice on giving it.
    const QString detail = consentRefused
        ? QStringLiteral("LG290P role mismatch: save the requested base role externally")
        : QStringLiteral(
              "No verified LG290P(03) identity; receiver configuration was not changed. UBX frames were "
              "received; this looks like a u-blox receiver");
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(consentRefused ? QStringLiteral("did not accept configuration") : QStringLiteral("session ended")));
    worker->fail(consentRefused ? GPSConnectionError::ConsentRequired : GPSConnectionError::ConfigFailed, detail);
    verifyExpectedLogMessage();
    QVERIFY(!receiver.hasReceiver());
    if (consentRefused) {
        QVERIFY(receiver.errorMessage().startsWith(QStringLiteral("Receiver configuration failed: %1.").arg(detail)));
        QVERIFY2(receiver.errorMessage().contains(QStringLiteral("connect manually and allow flash save and restart")), qPrintable(receiver.errorMessage()));
    } else {
        QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver configuration failed: %1. Reconnecting automatically.").arg(detail));
    }
    QVERIFY(_retryPending(receiver));
}

#endif

UT_REGISTER_TEST(GPSReceiverConnectionPolicyTest)
