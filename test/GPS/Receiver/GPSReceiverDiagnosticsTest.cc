#include "GPSReceiverDiagnosticsTest.h"

#include "GPSReceiverDiagnostics.h"
#include "GPSReceiverMessages.h"
#include "ManualScheduler.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"

using namespace GPSTest;
using namespace std::chrono_literals;

void GPSReceiverDiagnosticsTest::_availabilityAndRecovery()
{
    GPSReceiverHistory history;
    history.start(0, GPSType::ublox);
    QCOMPARE(history.snapshot(0).availabilityTenths, -1);
    QCOMPARE(history.snapshot(500).availabilityTenths, 0);
    history.ready(1000);
    const auto unplugged = GPSReceiverMessages::sessionEnded(GPSReceiverSessionOutcome::WaitingForPort, GPSConnectionError::DeviceError, {}, true);
    history.failed(5000, unplugged, {}, {});
    const auto loss = history.snapshot(5000);
    QCOMPARE(loss.availabilityTenths, 800);
    QCOMPARE(loss.connectedSeconds, 4);
    QVERIFY(!loss.lastDisconnect.isEmpty());
    QCOMPARE(loss.interruptions, 1);
    history.start(6000, GPSType::ublox);
    const auto failure = GPSReceiverMessages::sessionEnded(GPSReceiverSessionOutcome::Retrying, GPSConnectionError::OpenFailed, {}, false);
    history.failed(6500, failure, {}, {});
    history.start(7000, GPSType::ublox);
    const auto waiting = history.snapshot(7999);
    QCOMPARE(waiting.interruptions, 1);
    QCOMPARE(waiting.lastDisconnect, loss.lastDisconnect);
    QCOMPARE(waiting.outageSeconds, 2);
    QCOMPARE(waiting.recoveryMs, -1);
    history.ready(8000);
    const auto recovered = history.snapshot(10000);
    QCOMPARE(recovered.connectedSeconds, 6);
    QCOMPARE(recovered.availabilityTenths, 600);
    QCOMPARE(recovered.recoveryMs, 3000);
    QCOMPARE(recovered.outageSeconds, -1);
    QVERIFY(recovered.guidance.isEmpty());

    history.pause(10000);
    QCOMPARE(history.snapshot(40000).availabilityTenths, 600);
    history.start(40000, GPSType::ublox);
    history.ready(40000);
    QCOMPARE(history.snapshot(50000).availabilityTenths, 800);
    QCOMPARE(history.snapshot(50000).connectedSeconds, 16);
    QCOMPARE(history.snapshot(50000).interruptions, 1);
}

void GPSReceiverDiagnosticsTest::_unstableWindow()
{
    GPSReceiverHistory history;
    const auto failure = GPSReceiverMessages::sessionEnded(GPSReceiverSessionOutcome::Retrying, GPSConnectionError::OpenFailed, {}, false);
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto when = 1000 * attempt;
        history.start(when, GPSType::passive);
        QVERIFY(!history.snapshot(when).unstable);
        history.failed(when, failure, {}, {});
    }
    history.start(3000, GPSType::passive);
    history.ready(4000);
    QVERIFY(history.snapshot(59999).unstable);
    QVERIFY(!history.snapshot(60000).unstable);
    QCOMPARE(history.snapshot(60000).failures.size(), 3);
}

void GPSReceiverDiagnosticsTest::_failureAdvice_data()
{
    QTest::addColumn<GPSConnectionError>("error");
    QTest::addColumn<bool>("removed");
    QTest::addColumn<QString>("category");
    QTest::newRow("usb") << GPSConnectionError::DeviceError << true << QStringLiteral("Unplugged");
    QTest::newRow("open") << GPSConnectionError::OpenFailed << false << QStringLiteral("Open failed");
    QTest::newRow("detection") << GPSConnectionError::DetectionFailed << false << QStringLiteral("Detection failed");
    QTest::newRow("setup") << GPSConnectionError::ConfigFailed << false << QStringLiteral("Configuration failed");
    QTest::newRow("protocol") << GPSConnectionError::ProtocolError << false << QStringLiteral("Protocol error");
    QTest::newRow("device") << GPSConnectionError::DeviceError << false << QStringLiteral("Connection lost");
}

void GPSReceiverDiagnosticsTest::_failureAdvice()
{
    QFETCH(GPSConnectionError, error);
    QFETCH(bool, removed);
    QFETCH(QString, category);
    GPSReceiverHistory history;
    history.start(0, GPSType::automatic);
    history.detected(GPSType::ublox);
    const QString detail = QStringLiteral("private.example\n/dev/ttyUSB0\n<secret>");
    const auto failure = GPSReceiverMessages::sessionEnded(GPSReceiverSessionOutcome::None, error, detail, removed);
    QCOMPARE(failure.category, category);
    history.failed(10, failure, detail, {});
    const auto stats = history.snapshot(10);
    QVERIFY(!stats.guidance.isEmpty());
    QCOMPARE(stats.failures.size(), 1);
    QVERIFY(stats.failures.first().contains(detail));
    const QString report = history.report(stats, false);
    QVERIFY(report.contains(QStringLiteral("u-blox")));
    QVERIFY(report.contains(category));
    QVERIFY(!report.contains(QStringLiteral("private.example")));
    QVERIFY(!report.contains(QStringLiteral("ttyUSB0")));
    QVERIFY(!report.contains(QStringLiteral("secret")));
}

void GPSReceiverDiagnosticsTest::_firstFix()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration();
    configuration.base = fixedBaseAt(47, 8, 500);
    auto* worker = harness.startFixedBase(configuration);
    QVERIFY(worker);
    auto report = fixReport(GPSFixQuality::Fix3D);
    worker->position(report);
    QCOMPARE(receiver.diagnostics().firstFixMs, -1);
    report = fixReport(GPSFixQuality::Fix3D, 47.123456, 8.123456);
    report.navigation.timestampUs = scheduler.nowUs();
    QVERIFY(scheduler.advanceBy(GPSPositionReport::FRESHNESS_TIMEOUT));
    worker->position(report);
    QCOMPARE(receiver.diagnostics().firstFixMs, -1);
    report.navigation.timestampUs = scheduler.nowUs();
    for (const auto type : {GPSFixQuality::NoFix, GPSFixQuality::Unknown, GPSFixQuality::Extrapolated}) {
        report.navigation.fixType = type;
        worker->position(report);
        QCOMPARE(receiver.diagnostics().firstFixMs, -1);
    }
    QVERIFY(scheduler.advanceBy(123ms));
    report.navigation.timestampUs = scheduler.nowUs();
    QVERIFY(scheduler.advanceBy(300ms));
    report.navigation.fixType = GPSFixQuality::Fix2D;
    worker->position(report);
    const auto first = (GPSPositionReport::FRESHNESS_TIMEOUT + 123ms).count();
    QCOMPARE(receiver.diagnostics().firstFixMs, first);
    report.navigation.timestampUs = scheduler.nowUs();
    worker->position(report);
    QCOMPARE(receiver.diagnostics().firstFixMs, first);
    QVERIFY(!receiver.connectionReport().contains(QStringLiteral("47.123456")));
    receiver.clearConnectionHistory();
    QCOMPARE(receiver.diagnostics().firstFixMs, first);
    QCOMPARE(receiver.diagnostics().connectedSeconds, 0);
    receiver.disconnectReceiver();
    QCOMPARE(receiver.diagnostics().firstFixMs, -1);
}

void GPSReceiverDiagnosticsTest::_clearDuringRetry()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    receiver.tick();
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready(QStringLiteral("private-serial"));
    QVERIFY(!receiver.connectionReport().contains(QStringLiteral("private-serial")));
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    worker->fail(GPSConnectionError::DeviceError, QStringLiteral("private reason"));
    verifyExpectedLogMessage();
    const auto report = receiver.connectionReport();
    QVERIFY(report.contains(QStringLiteral("Retry in 1 s")));
    QVERIFY(!report.contains(QStringLiteral("private")));
    QVERIFY(!report.contains(configuration.tcpHost));
    receiver.clearConnectionHistory();
    const auto cleared = receiver.diagnostics();
    QCOMPARE(cleared.attempts, 0);
    QCOMPARE(cleared.interruptions, 0);
    QCOMPARE(cleared.retrySeconds, 1);
    QVERIFY(cleared.failures.isEmpty());
    QVERIFY(cleared.lastDisconnect.isEmpty());
    QVERIFY(receiver.reconnecting());
    QVERIFY(scheduler.advanceBy(1s));
    receiver.tick();
    QCOMPARE(harness.workers.count(), 2);
    QCOMPARE(receiver.diagnostics().attempts, 1);
}

UT_REGISTER_TEST(GPSReceiverDiagnosticsTest, TestLabel::Unit)
