#include "GPSReceiverTest.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtCore/QSemaphore>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtNetwork/QUdpSocket>
#include <QtTest/QSignalSpy>

#include "Corrections/Support/CorrectionFixture.h"
#include "Fixtures/RAIIFixtures.h"
#include "GPSCancellation.h"
#include "GPSCorrectionManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverMemory.h"
#include "GPSReceiverMessages.h"
#include "GPSReceiverWorker.h"
#include "GPSSettingsBindings.h"
#include "GPSSourceHealth.h"
#include "GPSTransport.h"
#include "GeoidHeight.h"
#include "ManualScheduler.h"
#include "NMEASentence.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIPGgaReporter.h"
#include "PositionManager.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/PassiveSerialTransport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"
#include "Transport/Support/UnusedUdpPort.h"
#include "UnitsSettings.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

/// Holds a receiver worker inside its transport factory until released. Destruction releases it, so a failed test
/// never leaves a worker blocked.
class BlockedTransportGate
{
public:
    BlockedTransportGate() = default;

    ~BlockedTransportGate() { release(); }

    BlockedTransportGate(const BlockedTransportGate&) = delete;
    BlockedTransportGate& operator=(const BlockedTransportGate&) = delete;

    /// Blocks until released, then reports whether the worker was cancelled meanwhile and opens no transport.
    GPSReceiverWorker::TransportFactory factory() const
    {
        return [state = _state](GPSCancelToken cancelToken) {
            state->entered.release();
            state->release.acquire();
            state->sawCancellation = cancelToken.isCancelled();
            return std::unique_ptr<GPSTransport>{};
        };
    }

    /// True once a worker is blocked in the factory.
    bool entered() const { return _state->entered.available() > 0; }

    /// Waits, without running the event loop, until a worker enters the factory.
    bool waitEntered(int timeoutMs) { return _state->entered.tryAcquire(1, timeoutMs); }

    void release() { _state->release.release(); }

    bool sawCancellation() const { return _state->sawCancellation; }

private:
    struct State
    {
        QSemaphore entered;
        QSemaphore release;
        std::atomic_bool sawCancellation = false;
    };

    std::shared_ptr<State> _state = std::make_shared<State>();
};

}  // namespace

void GPSReceiverTest::_logsFixTransitionsWithoutCoordinates()
{
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    const QString category = QStringLiteral("GPS.Receiver.GPSReceiver");
    const TestFixtures::LoggingCategoryFixture logging(category);
    const auto initialCount = GPSTest::debugMessages(category).size();
    expectLogMessage("GPS.Receiver.GPSReceiver", QtDebugMsg, QRegularExpression(QStringLiteral("Receiver fix changed:")));
    worker->position(fixReport(GPSFixQuality::Fix3D));
    verifyExpectedLogMessage();
    QCOMPARE(GPSTest::debugMessages(category).size(), initialCount + 1);
    expectLogMessage("GPS.Receiver.GPSReceiver", QtDebugMsg, QRegularExpression(QStringLiteral("Receiver fix changed: .*NoFix$")));
    worker->position(fixReport(GPSFixQuality::NoFix));
    verifyExpectedLogMessage();
    QCOMPARE(GPSTest::debugMessages(category).size(), initialCount + 2);
    receiver.disconnectReceiver();
    worker->position(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(GPSTest::debugMessages(category).size(), initialCount + 2);
    for (const QString& message : GPSTest::debugMessages(category)) {
        QVERIFY2(QRegularExpression(QStringLiteral("^Receiver fix changed: [\\w:]+$")).match(message).hasMatch(), qPrintable(message));
    }
}

UT_REGISTER_TEST(GPSReceiverTest)

void GPSReceiverTest::_outputOverflowWarning_data()
{
    QTest::addColumn<int>("manufacturer");
    QTest::addColumn<bool>("compact");
    QTest::addColumn<bool>("validBase");
    QTest::addColumn<QString>("warning");
    const int ublox = gpsReceiverManufacturerForType(GPSType::ublox);
    const QString dataWarning = QStringLiteral(
        "The receiver reported an output buffer overflow. Some data may have been lost. "
        "If this continues, try a higher baud rate or reduce the receiver's output.");
    QTest::newRow("survey-in") << ublox << false << false << dataWarning;
    QTest::newRow("base") << ublox << false << true
                          << QStringLiteral(
                                 "The receiver reported an output buffer overflow. Some corrections may have been lost. "
                                 "If this continues, try a higher baud rate or turn on Compact RTCM corrections (MSM4).");
    QTest::newRow("compact-base") << ublox << true << true
                                  << QStringLiteral(
                                         "The receiver reported an output buffer overflow. Some corrections may have been lost. "
                                         "If this continues, try a higher baud rate.");
    QTest::newRow("passive") << kPassiveManufacturer << false << false << dataWarning;
}

void GPSReceiverTest::_outputOverflowWarning()
{
    QFETCH(int, manufacturer);
    QFETCH(bool, compact);
    QFETCH(bool, validBase);
    QFETCH(QString, warning);
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration(manufacturer);
    configuration.base.compactObservations = compact;
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    const auto start = [&] {
        worker->ready();
        if (manufacturer != kPassiveManufacturer) {
            worker->survey({.valid = validBase, .active = !validBase});
        }
    };
    start();
    QSignalSpy errors(&receiver, &GPSReceiver::errorMessageChanged);
    auto report = fixReport(GPSFixQuality::Fix3D);
    worker->position(report);
    QVERIFY(receiver.errorMessage().isEmpty());
    report.integrity.outputOverflowUs = 100;
    worker->position(report);
    QCOMPARE(receiver.errorMessage(), warning);
    QCOMPARE(errors.size(), 1);

    // Every position repeats the latest overflow; only a new one restarts the warning's time.
    QVERIFY(scheduler.advanceBy(GPSReceiver::OUTPUT_OVERFLOW_WARNING_DURATION - 1s));
    worker->position(report);
    QCOMPARE(receiver.errorMessage(), warning);
    QVERIFY(scheduler.advanceBy(1s));
    QVERIFY(receiver.errorMessage().isEmpty());
    QCOMPARE(errors.size(), 2);
    report.integrity.outputOverflowUs = 200;
    worker->position(report);
    QVERIFY(scheduler.advanceBy(20s));
    report.integrity.outputOverflowUs = 300;
    worker->position(report);
    QVERIFY(scheduler.advanceBy(20s));
    QCOMPARE(receiver.errorMessage(), warning);
    QCOMPARE(errors.size(), 3);

    // A connection or input problem takes precedence, and the warning returns once it clears.
    worker->input(GPSInputProblem::NotGNSS);
    QCOMPARE(receiver.errorMessage(), QStringLiteral("Receiving data that isn't GNSS output. Check the device and baud rate."));
    worker->input(GPSInputProblem::None);
    QCOMPARE(receiver.errorMessage(), warning);

    // A new session starts without it, and the old session's expiry does not touch it.
    receiver.disconnectReceiver();
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(receiver.connectReceiver());
    worker = harness.workers.current();
    QVERIFY(worker);
    start();
    errors.clear();
    report.integrity.outputOverflowUs = 0;
    worker->position(report);
    QVERIFY(scheduler.advanceBy(GPSReceiver::OUTPUT_OVERFLOW_WARNING_DURATION));
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(errors.isEmpty());
    report.integrity.outputOverflowUs = 300;
    worker->position(report);
    QCOMPARE(receiver.errorMessage(), warning);
}

void GPSReceiverTest::_outputOverflowAcrossSurveyCompletion()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    worker->survey({.active = true});
    auto report = fixReport(GPSFixQuality::Fix3D);
    report.integrity.outputOverflowUs = 100;
    worker->position(report);
    const QString surveyWarning = receiver.errorMessage();
    QVERIFY(surveyWarning.contains(QStringLiteral("Some data may have been lost")));

    QVERIFY(scheduler.advanceBy(GPSReceiver::OUTPUT_OVERFLOW_WARNING_DURATION - 1s));
    worker->survey({.valid = true});
    worker->position(report);
    QCOMPARE(receiver.errorMessage(), surveyWarning);
    QVERIFY(scheduler.advanceBy(1s));
    QVERIFY(receiver.errorMessage().isEmpty());

    report.integrity.outputOverflowUs = 200;
    worker->position(report);
    QVERIFY(receiver.errorMessage().contains(QStringLiteral("Some corrections may have been lost")));
    QVERIFY(scheduler.advanceBy(GPSReceiver::OUTPUT_OVERFLOW_WARNING_DURATION));
    QVERIFY(receiver.errorMessage().isEmpty());
}

void GPSReceiverTest::_automaticConnection()
{
    RTKSettings settings;
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    GPSSettingsBindings::bindReceiver(&settings, &receiver);
    settings.receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings.baseReceiverManufacturers()->setRawValue(GPS_AUTOMATIC_MANUFACTURER);
    settings.connectionType()->setRawValue(RTKSettings::Tcp);
    settings.tcpHost()->setRawValue(QStringLiteral("rtk.example"));
    settings.tcpPort()->setRawValue(2101);
    settings.useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseReceiverAveraging));

    // Consent and receiver-managed averaging are checked against the detected family, on the worker.
    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.connectReceiver());
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    QCOMPARE(worker->type(), GPSType::automatic);
    QVERIFY(worker->capturedConfig().allowPersistentChanges);
    QVERIFY(std::holds_alternative<GPSBaseStationConfig::ReceiverAveraging>(worker->capturedConfig().base.mode));
    QCOMPARE(receiver._activeManufacturer(), GPS_AUTOMATIC_MANUFACTURER);
    QVERIFY(receiver.activePresentation().automatic);
    QVERIFY(receiver.detectedReceiver().isEmpty());

    QSignalSpy changed(&receiver, &GPSReceiver::receiverChanged);
    worker->detected(GPSType::unicore);
    QCOMPARE(changed.size(), 1);
    QCOMPARE(receiver.detectedReceiver(), QStringLiteral("Unicore"));
    QCOMPARE(receiver._activeManufacturer(), gpsReceiverManufacturerForType(GPSType::unicore));
    QVERIFY(receiver.activePresentation().receiverAveraging);
    worker->ready(QStringLiteral("UM982 R4.10Build15434"));
    QVERIFY(receiver.facts()->telemetryAvailable());
    QCOMPARE(receiver.detectedReceiver(), QStringLiteral("Unicore"));
    // Automatic stays selected whatever it detects.
    QCOMPARE(settings.baseReceiverManufacturers()->rawValue().toInt(), GPS_AUTOMATIC_MANUFACTURER);

    receiver.disconnectReceiver();
    QVERIFY(receiver.detectedReceiver().isEmpty());
    // A specific family ignores detections and does not replace the saved manufacturer either.
    const int ublox = gpsReceiverManufacturerForType(GPSType::ublox);
    settings.baseReceiverManufacturers()->setRawValue(ublox);
    settings.useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn));
    QVERIFY(receiver.connectReceiver());
    harness.workers.current()->detected(GPSType::septentrio);
    QVERIFY(receiver.detectedReceiver().isEmpty());
    QCOMPARE(receiver._activeManufacturer(), ublox);
    QCOMPARE(settings.baseReceiverManufacturers()->rawValue().toInt(), ublox);
    receiver.disconnectReceiver();
}

void GPSReceiverTest::_baseCorrectionStatus_data()
{
    QTest::addColumn<GPSType>("family");
    QTest::addColumn<bool>("automatic");
    QTest::newRow("ublox") << GPSType::ublox << false;
    QTest::newRow("detected-ublox") << GPSType::ublox << true;
    QTest::newRow("septentrio") << GPSType::septentrio << false;
    QTest::newRow("detected-septentrio") << GPSType::septentrio << true;
}

void GPSReceiverTest::_baseCorrectionStatus()
{
    QFETCH(GPSType, family);
    QFETCH(bool, automatic);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(automatic ? GPS_AUTOMATIC_MANUFACTURER : gpsReceiverManufacturerForType(family))));
    auto* const worker = harness.workers.current();
    if (automatic) {
        worker->detected(family);
    }
    const QString connected = GPSReceiver::tr("Receiver connected");
    const QString waiting = family == GPSType::septentrio ? connected : GPSReceiver::tr("Waiting for a valid base position before forwarding corrections.");
    const QString active = family == GPSType::septentrio
        ? GPSReceiver::tr("Survey-In active")
        : GPSReceiver::tr("Survey-In is collecting observations for the minimum time. Corrections are on hold.");
    QStringList changes;
    QObject observer;
    connect(&receiver, &GPSReceiver::statusTextChanged, &observer, [&] { changes.append(receiver.statusText()); });
    worker->ready();
    QCOMPARE(receiver.statusText(), waiting);
    worker->survey({.active = true});
    QCOMPARE(receiver.statusText(), active);
    worker->survey({.valid = true});
    QCOMPARE(receiver.statusText(), connected);
    worker->survey({});
    QCOMPARE(receiver.statusText(), waiting);
    QStringList expected{waiting, active, connected};
    if (family != GPSType::septentrio) {
        expected.append(waiting);
    }
    QCOMPARE(changes, expected);
}

void GPSReceiverTest::_surveyAccuracyWarning_data()
{
    QTest::addColumn<GPSSurveyReport>("report");
    QTest::addColumn<QString>("message");
    QTest::addColumn<bool>("overdue");
    const auto survey = [](std::chrono::seconds duration, std::optional<double> accuracy) {
        return GPSSurveyReport{.meanAccuracyMeters = accuracy, .duration = duration, .active = true};
    };
    QTest::newRow("before-minimum") << survey(59s, 1.0) << "minimum time" << false;
    QTest::newRow("minimum-met") << survey(60s, 3.0) << "Waiting for the survey" << false;
    QTest::newRow("before-grace-period-ends") << survey(239s, 3.0) << "Waiting for the survey" << false;
    QTest::newRow("missing-estimate") << survey(240s, std::nullopt) << "accuracy estimate" << false;
    QTest::newRow("negative-estimate") << survey(240s, -1.0) << "accuracy estimate" << false;
    QTest::newRow("zero-estimate") << survey(240s, 0.0) << "receiver confirmation" << false;
    QTest::newRow("exact-limit") << survey(240s, 1.4) << "receiver confirmation" << false;
    // NAV-SVIN converts 0.1 mm units by multiplication, which can round just above the configured double.
    QTest::newRow("wire-at-limit") << survey(240s, 14000 * 1e-4) << "receiver confirmation" << false;
    QTest::newRow("wire-above-limit") << survey(240s, 14001 * 1e-4) << "still above the accuracy limit" << true;
}

void GPSReceiverTest::_surveyAccuracyWarning()
{
    QFETCH(GPSSurveyReport, report);
    QFETCH(QString, message);
    QFETCH(bool, overdue);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto config = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    config.base = surveyInBase(1.4, 60s);
    QVERIFY(connectOverTcp(receiver, config));
    auto* worker = harness.workers.current();
    worker->detected(GPSType::ublox);
    worker->ready();
    worker->survey(report);
    QCOMPARE(receiver.surveyOverdue(), overdue);
    QVERIFY2(receiver.statusText().contains(message), qPrintable(receiver.statusText()));
    QVERIFY(receiver.statusText().contains(QStringLiteral("Corrections are on hold")));
}

void GPSReceiverTest::_surveyWarningTransitions()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 359s, .active = true});

    QSignalSpy changes(&receiver, &GPSReceiver::statusTextChanged);
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 360s, .active = true});
    QVERIFY(receiver.surveyOverdue());
    const QString warning = receiver.statusText();
    worker->survey({.meanAccuracyMeters = 2.5, .duration = 361s, .active = true});
    QCOMPARE(changes.size(), 1);
    worker->survey({.duration = 362s, .active = true});
    QVERIFY(!receiver.surveyOverdue());
    QCOMPARE(changes.size(), 2);
    worker->survey({.meanAccuracyMeters = 0.0, .duration = 363s, .active = true});
    worker->survey({.meanAccuracyMeters = 2.0, .duration = 364s, .active = true});
    QCOMPARE(changes.size(), 3);
    worker->survey({.meanAccuracyMeters = 2.5, .duration = 365s, .active = true});
    QCOMPARE(receiver.statusText(), warning);
    worker->survey({});
    QVERIFY(!receiver.surveyOverdue());
    QVERIFY(!receiver.statusText().contains(QStringLiteral("Survey-In")));
    worker->survey({.meanAccuracyMeters = 2.5, .duration = 1s, .active = true});
    QVERIFY(receiver.statusText().contains(QStringLiteral("minimum time")));
    worker->survey({.meanAccuracyMeters = 2.5, .duration = 366s, .valid = true});
    QCOMPARE(receiver.statusText(), GPSReceiver::tr("Receiver connected"));
    QCOMPARE(changes.size(), 7);
    receiver.disconnectReceiver();
    QVERIFY(receiver.statusText().isEmpty());
}

void GPSReceiverTest::_notificationsFollowCompletedConnection()
{
    BlockedTransportGate gate;
    GPSReceiver receiver;
    receiver.setWorkerFactory(workerFactory(gate.factory()));
    auto configuration = receiverConfiguration();
    useTcp(configuration);
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    receiver.setConnectionError(QStringLiteral("previous failure"));
    receiver._emitChanges();
    QPointer<GPSReceiverWorker> worker;
    const auto cleanup = qScopeGuard([&] {
        if (worker) {
            worker->stop();
        }
        gate.release();
        receiver.shutdown();
    });
    QStringList notifications;
    // Destroyed before the cleanup, whose disconnect is not part of the connection being observed.
    QObject observer;
    const auto observe = [&](const QString& notification) {
        // Each notification arrives once, after the connection is installed.
        QVERIFY(receiver.hasReceiver());
        QCOMPARE(receiver._activeManufacturer(), gpsReceiverManufacturerForType(GPSType::ublox));
        QVERIFY(receiver.errorMessage().isEmpty());
        notifications.append(notification);
    };
    connect(&receiver, &GPSReceiver::errorMessageChanged, &observer, [&] { observe(QStringLiteral("error")); });
    connect(&receiver, &GPSReceiver::receiverChanged, &observer, [&] { observe(QStringLiteral("receiver")); });
    QVERIFY(receiver.connectReceiver());
    worker = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(worker);
    notifications.sort();
    QCOMPARE(notifications, (QStringList{QStringLiteral("error"), QStringLiteral("receiver")}));
}

void GPSReceiverTest::_receiverPublishesGcsPosition()
{
    PositionManager positions;
    ScriptedGPSReceiver harness(nullptr, {.positions = &positions});
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    GPSPositionReport report = fixReport(GPSFixQuality::RTKFixed, 47.25, 8.5);
    report.navigation.altitudeMslMeters = 450;
    report.navigation.horizontalAccuracyMeters = 0.02f;
    worker->position(report);
    // Registration waits until the receiver is configured.
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::None);

    worker->ready();
    worker->position(report);
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::Receiver);
    QCOMPARE(positions.gcsPosition().latitude(), 47.25);
    QCOMPARE(positions.gcsPositionHorizontalAccuracy(), qreal(0.02f));
    QCOMPARE(gpsFixQualityFromValue(receiver.facts()->fixType()->rawValue().toInt()), GPSFixQuality::RTKFixed);

    receiver.disconnectReceiver();
    QVERIFY(!positions.gcsPosition().isValid());
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::None);
    QVERIFY(!receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga));
    worker->position(report);
    QVERIFY(!receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga));
}

void GPSReceiverTest::_messageAge()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, -1);
    worker->recordDecodedMessage(scheduler.nowMs());
    QVERIFY(scheduler.advanceBy(2999ms));
    receiver.tick();
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, 2);
    worker->recordDecodedMessage(scheduler.nowMs());
    receiver.tick();
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, 0);

    receiver.disconnectReceiver();
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, -1);
    QVERIFY(receiver.connectReceiver());
    harness.workers.current()->ready();
    worker->recordDecodedMessage(scheduler.nowMs());
    receiver.tick();
    QCOMPARE(receiver.diagnostics().messageAgeSeconds, -1);
}

void GPSReceiverTest::_delayedEpochKeepsPositionReceipt()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    auto report = fixReport(GPSFixQuality::Fix3D, 47.25, 8.5);
    report.navigation.timestampUs = scheduler.nowUs();
    QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT));
    worker->position(report);
    QVERIFY(!receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga));
    report.navigation.timestampUs = scheduler.nowUs();
    worker->position(report);
    QVERIFY(receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga));
}

void GPSReceiverTest::_lateSatelliteCount()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    auto report = fixReport(GPSFixQuality::Fix3D, 47.25, 8.5);
    report.navigation.satellitesUsed = 8;
    const auto first = scheduler.nowUs();
    report.navigation.timestampUs = first;
    worker->position(report);
    QVERIFY(scheduler.advanceBy(1s));
    const auto second = scheduler.nowUs();
    report.navigation.timestampUs = second;
    worker->position(report);

    QSignalSpy changed(receiver._positionHealth, &GPSSourceHealth::positionChanged);
    const auto accepted = [&receiver]() { return receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga); };
    worker->satellites({.used = 6});
    worker->satellites({.used = 12, .positionUsage = GPSSatelliteReport::PositionUsage{first, 12}});
    const auto unchanged = accepted();
    QVERIFY(unchanged);
    QCOMPARE(unchanged->satellitesUsed, std::optional<int>(8));

    QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT - 1ms));
    worker->satellites({.used = 0, .positionUsage = GPSSatelliteReport::PositionUsage{second, 0}});
    const auto corrected = accepted();
    QVERIFY(corrected);
    QCOMPARE(corrected->satellitesUsed, std::optional<int>(0));
    QCOMPARE(corrected->monotonicTimestampUs, second);
    QCOMPARE(changed.count(), 0);
    QVERIFY(scheduler.advanceBy(1ms));
    worker->satellites({.used = 14, .positionUsage = GPSSatelliteReport::PositionUsage{second, 14}});
    QVERIFY(!accepted());
    QCOMPARE(changed.count(), 1);
}

void GPSReceiverTest::_fixedBaseCheck()
{
    using Result = GPSFixedBaseCheck::Result;
    auto* const units = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration();
    configuration.base.mode = GPSBaseStationConfig::Fixed{.position = kSurveyedPosition, .accuracyMeters = 0.5f};
    QVERIFY(connectOverTcp(receiver, configuration));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    // u-blox waits inside configure(), before the worker announces readiness.
    worker->survey({.fixedCheck = GPSFixedBaseCheck{}});
    QVERIFY(receiver.statusText().contains(QStringLiteral("Waiting for the receiver")));
    QVERIFY(receiver.statusText().contains(QStringLiteral("30 seconds")));
    QVERIFY(receiver.statusText().contains(QStringLiteral("without checking it")));
    QVERIFY(!receiver.fixedBaseMismatch());
    worker->survey({.position = kSurveyedPosition, .valid = true, .fixedCheck = GPSFixedBaseCheck{Result::Implausible, 300.}});
    worker->ready();
    QVERIFY(receiver.fixedBaseMismatch());
    QVERIFY(receiver.statusText().contains(QStringLiteral("300")));
    QVERIFY(receiver.statusText().contains(QStringLiteral("Check the site")));
    QVERIFY(receiver.errorMessage().isEmpty());
    QCOMPARE(receiver.summaryLabel(), QStringLiteral("Check site"));
    QVERIFY(!receiver.facts()->canSaveCurrentBasePosition());

    QSignalSpy changes(&receiver, &GPSReceiver::statusTextChanged);
    worker->survey({.position = kSurveyedPosition, .valid = true});
    QCOMPARE(changes.size(), 0);
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QCOMPARE(changes.size(), 1);
    QVERIFY(receiver.statusText().contains(QStringLiteral("%L1 ft").arg(984.3, 0, 'f', 1)));
    QVERIFY(receiver.fixedBaseMismatch());
    receiver.disconnectReceiver();
    QVERIFY(!receiver.fixedBaseMismatch());
    QVERIFY(!receiver.statusText().contains(QStringLiteral("984")));

    configuration.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::trimble);
    QVERIFY(connectOverTcp(receiver, configuration));
    worker = harness.workers.current();
    worker->ready();
    QVERIFY(!receiver.fixedBaseMismatch());
    worker->survey({.active = true, .fixedCheck = GPSFixedBaseCheck{}});
    QVERIFY(receiver.statusText().contains(QStringLiteral("Waiting for the receiver")));
    QVERIFY(!receiver.statusText().contains(QStringLiteral("30 seconds")));
    worker->survey({.valid = true, .fixedCheck = GPSFixedBaseCheck{Result::Unchecked}});
    QVERIFY(receiver.statusText().contains(QStringLiteral("No independent fix")));
    worker->survey({.valid = true, .fixedCheck = GPSFixedBaseCheck{Result::Plausible, 12.}});
    QVERIFY(receiver.statusText().contains(QStringLiteral("%L1 ft").arg(39.4, 0, 'f', 1)));
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    QVERIFY(receiver.statusText().contains(QStringLiteral("%L1 m").arg(12., 0, 'f', 1)));
    QVERIFY(!receiver.statusText().contains(QStringLiteral("estimated accuracy")));
    worker->survey({.valid = true, .fixedCheck = GPSFixedBaseCheck{Result::Plausible, 12., 48.}});
    QVERIFY(receiver.statusText().contains(QStringLiteral("estimated accuracy of the measured position is %L1 m").arg(48., 0, 'f', 1)));
    QVERIFY(!receiver.fixedBaseMismatch());
    QCOMPARE(receiver.summaryLabel(), QStringLiteral("Base"));
}

void GPSReceiverTest::_fixedBaseOutput_data()
{
    QTest::addColumn<QByteArray>("frame");
    QTest::addColumn<GPSEllipsoidPosition>("station");
    QTest::addColumn<double>("offset");
    QTest::addColumn<bool>("mismatch");
    const GPSEllipsoidPosition recorded{32.0658325449, 34.7738190354, 72.1342};
    const GPSEllipsoidPosition sydney{-33.8688197, 151.2092955, 58.5};
    QTest::newRow("1005") << rtcmStation1005() << recorded << 0. << false;
    QTest::newRow("1006-height-already-in-position") << rtcmStation1006() << sydney << 0. << false;
    QTest::newRow("within-tolerance") << rtcmStation1006() << sydney << 0.09 << false;
    QTest::newRow("wrong-height") << rtcmStation1006() << sydney << -0.11 << true;
    QTest::newRow("wrong-1005") << rtcmStation1005() << recorded << 2. << true;

    // Station zero at (6378137.2, 0, 0) in ECEF, 20 cm above the WGS84 ellipsoid.
    const auto reference = rtcmBytes(QByteArray::fromHex("3ed000000ed9aa806000000000000000000000"));
    const GPSEllipsoidPosition equator{0., 0., 0.2};
    QTest::newRow("below-by-one-wire-unit") << reference << equator << 0.0999 << false;
    QTest::newRow("at-ten-centimeters") << reference << equator << 0.1 << false;
    QTest::newRow("above-by-one-wire-unit") << reference << equator << 0.1001 << true;
}

void GPSReceiverTest::_fixedBaseOutput()
{
    QFETCH(QByteArray, frame);
    QFETCH(GPSEllipsoidPosition, station);
    QFETCH(double, offset);
    QFETCH(bool, mismatch);
    CorrectionFixture fixture(std::nullopt);
    ScriptedGPSReceiver harness(&fixture.scheduler, {.corrections = &fixture.corrections});
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration();
    config.base = fixedBaseAt(station.latitudeDegrees, station.longitudeDegrees, station.altitudeMeters + offset);
    auto* worker = harness.startFixedBase(config);
    QVERIFY(worker);
    QList<QByteArray> routed;
    captureVehiclePackets(fixture.corrections, routed);
    worker->rtcm(frame, fixture.scheduler.nowMs());
    QCOMPARE(routed, QList<QByteArray>{frame});
    QCOMPARE(receiver.fixedBaseMismatch(), mismatch);
    QVERIFY(receiver.statusText().contains(mismatch ? QStringLiteral("differs") : QStringLiteral("matches")));
    QCOMPARE(receiver.summaryLabel(), mismatch ? QStringLiteral("Check site") : QStringLiteral("Base"));

    // Settings for a future connection must not change the comparison for this receiver.
    useTcp(config);
    std::get<GPSBaseStationConfig::Fixed>(config.base.mode).position.altitudeMeters -= offset + (mismatch ? 0. : 50.);
    receiver.setConfiguration(config);
    worker->rtcm(frame, fixture.scheduler.nowMs());
    QCOMPARE(receiver.fixedBaseMismatch(), mismatch);
    worker->rtcm(rtcmMessage(1005), fixture.scheduler.nowMs());
    QCOMPARE(receiver.fixedBaseMismatch(), mismatch);

    receiver.disconnectReceiver();
    QVERIFY(!receiver.fixedBaseMismatch());
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    harness.workers.current()->ready();
    harness.workers.current()->rtcm(frame, fixture.scheduler.nowMs());
    QVERIFY(!receiver.fixedBaseMismatch());
    QVERIFY(!receiver.statusText().contains(QStringLiteral("configured antenna")));
}

void GPSReceiverTest::_fixedBaseStationHandover()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration();
    config.base = fixedBaseAt(-33.8688197, 151.2092955, 58.5);
    auto* worker = harness.startFixedBase(config);
    QVERIFY(worker);
    const auto observe = [&](uint16_t id) { worker->rtcm(rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = id}), scheduler.nowMs()); };
    observe(0);
    worker->rtcm(rtcmStation1005(), scheduler.nowMs());
    QVERIFY(receiver.fixedBaseMismatch());
    QSignalSpy changes(&receiver, &GPSReceiver::statusTextChanged);
    worker->rtcm(rtcmStation1006(), scheduler.nowMs());
    QVERIFY(receiver.fixedBaseMismatch());
    QCOMPARE(changes.count(), 0);
    observe(4095);
    QVERIFY(!receiver.fixedBaseMismatch());
    QVERIFY(receiver.statusText().contains(QStringLiteral("matches")));
    QCOMPARE(changes.count(), 1);

    observe(42);
    QVERIFY(!receiver.statusText().contains(QStringLiteral("matches")));
    worker->rtcm(rtcmStation1005(), scheduler.nowMs());
    QVERIFY(!receiver.fixedBaseMismatch());
    observe(0);
    QVERIFY(receiver.fixedBaseMismatch());

    worker->rtcm(rtcmStation1006(), scheduler.nowMs());
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT));
    observe(4095);
    QVERIFY(!receiver.statusText().contains(QStringLiteral("matches")));
}

void GPSReceiverTest::_fixedBaseOutputComponents()
{
    auto* const units = SettingsManager::instance()->unitsSettings();
    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);
    CorrectionFixture fixture(std::nullopt);
    ScriptedGPSReceiver harness(&fixture.scheduler, {.corrections = &fixture.corrections});
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration();
    config.base = fixedBaseAt(0., 0.00001, 1.2);
    auto* worker = harness.startFixedBase(config);
    QVERIFY(worker);
    // At the equator the station is 1.113 m west and 1 m below the configured antenna.
    worker->rtcm(rtcmBytes(QByteArray::fromHex("3ed000000ed9aa806000000000000000000000")), fixture.scheduler.nowMs());
    QVERIFY(receiver.statusText().contains(QStringLiteral("Horizontal offset %L1 m").arg(1.11, 0, 'f', 2)));
    QVERIFY(receiver.statusText().contains(QStringLiteral("Height difference %L1 ft").arg(-3.28, 0, 'f', 2)));
    QSignalSpy changed(&receiver, &GPSReceiver::statusTextChanged);
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    QCOMPARE(changed.size(), 1);
    QVERIFY(receiver.statusText().contains(QStringLiteral("Height difference %L1 m").arg(-1., 0, 'f', 2)));
    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QCOMPARE(changed.size(), 2);
    QVERIFY(receiver.statusText().contains(QStringLiteral("Horizontal offset %L1 ft").arg(3.65, 0, 'f', 2)));
}

void GPSReceiverTest::_fixedBaseOutputExpiry()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration();
    config.base = fixedBaseAt(-33.8688197, 151.2092955, 58.5);
    auto* worker = harness.startFixedBase(config);
    QVERIFY(worker);
    worker->rtcm(rtcmStation1005(), scheduler.nowMs());
    QVERIFY(receiver.fixedBaseMismatch());
    worker->rtcm(rtcmStation1006(), scheduler.nowMs());
    QVERIFY(!receiver.fixedBaseMismatch());
    worker->rtcm(rtcmStation1005(), scheduler.nowMs());
    const auto previous = scheduler.nowMs();
    QSignalSpy changes(&receiver, &GPSReceiver::statusTextChanged);
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT));
    receiver.tick();
    QVERIFY(!receiver.fixedBaseMismatch());
    QCOMPARE(changes.count(), 1);
    worker->rtcm(rtcmMessage(1074), scheduler.nowMs());
    worker->rtcm(rtcmStation1005(), previous);
    QVERIFY(!receiver.fixedBaseMismatch());

    worker->rtcm(rtcmStation1005(), scheduler.nowMs());
    for (int i = 0; i < 15; ++i) {
        QVERIFY(receiver.fixedBaseMismatch());
        QVERIFY(scheduler.advanceBy(4s));
        worker->rtcm(rtcmMessage(1074), scheduler.nowMs());
    }
    QVERIFY(!receiver.fixedBaseMismatch());
    worker->survey({.valid = true, .fixedCheck = GPSFixedBaseCheck{GPSFixedBaseCheck::Result::Implausible, 120.}});
    worker->rtcm(rtcmStation1006(), scheduler.nowMs());
    QVERIFY(receiver.fixedBaseMismatch());
    QVERIFY(receiver.statusText().contains(QStringLiteral("measured position")));
    QVERIFY(receiver.statusText().contains(QStringLiteral("matches")));
}

void GPSReceiverTest::_unexpectedConstellations_data()
{
    QTest::addColumn<GPSType>("family");
    QTest::addColumn<int>("message");
    QTest::addColumn<QString>("expected");
    QTest::newRow("glonass") << GPSType::ublox << 1087 << QStringLiteral("GLONASS");
    QTest::newRow("galileo") << GPSType::unicore << 1094 << QStringLiteral("Galileo");
    QTest::newRow("beidou") << GPSType::ublox << 1124 << QStringLiteral("BeiDou");
    QTest::newRow("qzss") << GPSType::trimble << 1114 << QStringLiteral("QZSS");
    QTest::newRow("no-qzss-control") << GPSType::ublox << 1114 << QString();
    QTest::newRow("standard-output") << GPSType::septentrio << 1087 << QString();
    QTest::newRow("always-gps") << GPSType::ublox << 1074 << QString();
}

void GPSReceiverTest::_unexpectedConstellations()
{
    QFETCH(GPSType, family);
    QFETCH(int, message);
    QFETCH(QString, expected);
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    config.base.mode = GPSBaseStationConfig::Fixed{.position = kSurveyedPosition};
    config.base.correctionConstellations = {};
    config.base.compactObservations = message % 10 == 4;
    QVERIFY(connectOverTcp(receiver, config));
    auto* worker = harness.workers.current();
    worker->detected(family);
    worker->ready();
    worker->survey({.valid = true});
    const auto observations = [&](uint32_t epoch) { worker->rtcm(rtcmMsmFrame(message, 3, epoch), scheduler.nowMs()); };
    observations(1000);
    QVERIFY(receiver.correctionOutputWarning().isEmpty());
    QVERIFY(scheduler.advanceBy(1s));
    observations(2000);
    receiver.tick();
    QCOMPARE(receiver.correctionOutputWarning().isEmpty(), expected.isEmpty());
    QVERIFY(receiver.correctionOutputWarning().contains(expected));
    QVERIFY(!receiver.fixedBaseMismatch());
    QVERIFY(receiver.errorMessage().isEmpty());
    const QString warning = receiver.correctionOutputWarning();
    config.base.correctionConstellations = GPS_ALL_CORRECTION_CONSTELLATIONS;
    useTcp(config);
    receiver.setConfiguration(config);
    QCOMPARE(receiver.correctionOutputWarning(), warning);
    receiver.disconnectReceiver();
    QVERIFY(receiver.correctionOutputWarning().isEmpty());
    QVERIFY(connectOverTcp(receiver, config));
    worker = harness.workers.current();
    worker->detected(family);
    worker->ready();
    worker->survey({.valid = true});
    observations(3000);
    QVERIFY(scheduler.advanceBy(1s));
    observations(4000);
    QVERIFY(receiver.correctionOutputWarning().isEmpty());
}

void GPSReceiverTest::_baseSourceNotSelected_data()
{
    QTest::addColumn<GPSCorrectionSettings::CorrectionSource>("source");
    QTest::addColumn<QString>("expected");
    QTest::newRow("automatic") << GPSCorrectionSettings::HighestPriority << QString();
    QTest::newRow("base") << GPSCorrectionSettings::LocalReceiver << QString();
    QTest::newRow("ntrip") << GPSCorrectionSettings::Ntrip << QStringLiteral("NTRIP");
    QTest::newRow("udp") << GPSCorrectionSettings::Udp << QStringLiteral("UDP");
}

void GPSReceiverTest::_baseSourceNotSelected()
{
    QFETCH(GPSCorrectionSettings::CorrectionSource, source);
    QFETCH(QString, expected);
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    ScriptedGPSReceiver harness(&scheduler, {.corrections = &corrections});
    GPSCorrectionManager::Configuration routing;
    routing.source = source;
    corrections.setConfiguration(routing);
    auto config = receiverConfiguration();
    config.base.mode = GPSBaseStationConfig::Fixed{.position = kSurveyedPosition};
    QVERIFY(harness.startFixedBase(config));
    harness.receiver.tick();
    QCOMPARE(harness.receiver.correctionOutputWarning().isEmpty(), expected.isEmpty());
    QVERIFY(harness.receiver.correctionOutputWarning().contains(expected));

    // The warning follows the setting while the base runs.
    QSignalSpy changes(&harness.receiver, &GPSReceiver::receiverChanged);
    corrections.setConfiguration({});
    harness.receiver.tick();
    QVERIFY(harness.receiver.correctionOutputWarning().isEmpty());
    QCOMPARE(changes.size(), expected.isEmpty() ? 0 : 1);
}

void GPSReceiverTest::_unexpectedMsmFormat_data()
{
    QTest::addColumn<GPSType>("family");
    QTest::addColumn<bool>("compact");
    QTest::addColumn<int>("message");
    QTest::addColumn<bool>("warn");
    QTest::newRow("requested-msm4") << GPSType::ublox << true << 1077 << true;
    QTest::newRow("requested-msm7") << GPSType::ublox << false << 1094 << true;
    QTest::newRow("msm4") << GPSType::ublox << true << 1084 << false;
    QTest::newRow("msm7") << GPSType::ublox << false << 1127 << false;
    QTest::newRow("uncontrolled-qzss") << GPSType::ublox << true << 1117 << false;
    QTest::newRow("other-format") << GPSType::ublox << false << 1075 << false;
    QTest::newRow("automatic-fallback") << GPSType::unicore << true << 1077 << false;
    QTest::newRow("no-format-selection") << GPSType::septentrio << false << 1074 << false;
}

void GPSReceiverTest::_unexpectedMsmFormat()
{
    QFETCH(GPSType, family);
    QFETCH(bool, compact);
    QFETCH(int, message);
    QFETCH(bool, warn);
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    auto& receiver = harness.receiver;
    auto config = receiverConfiguration(GPS_AUTOMATIC_MANUFACTURER);
    config.base.compactObservations = compact;
    QVERIFY(connectOverTcp(receiver, config));
    auto* worker = harness.workers.current();
    worker->detected(family);
    worker->ready();
    worker->survey({.valid = true});
    worker->rtcm(rtcmMsmFrame(message, 3, 1000), scheduler.nowMs());
    QVERIFY(receiver.correctionOutputWarning().isEmpty());
    QVERIFY(scheduler.advanceBy(1s));
    worker->rtcm(rtcmMsmFrame(message, 3, 2000), scheduler.nowMs());
    receiver.tick();
    const QString warning = receiver.correctionOutputWarning();
    QCOMPARE(!warning.isEmpty(), warn);
    if (warn) {
        QVERIFY(warning.contains(compact ? QStringLiteral("MSM7 observations with MSM4 selected") : QStringLiteral("MSM4 observations with MSM7 selected")));
    }
    config.base.compactObservations = !compact;
    useTcp(config);
    receiver.setConfiguration(config);
    QCOMPARE(receiver.correctionOutputWarning(), warning);
    QVERIFY(scheduler.advanceBy(5s));
    receiver.tick();
    QVERIFY(receiver.correctionOutputWarning().isEmpty());
}

void GPSReceiverTest::_fixedBaseDistance_data()
{
    using Result = GPSFixedBaseCheck::Result;
    QTest::addColumn<double>("meters");
    QTest::addColumn<Result>("result");
    QTest::addColumn<QString>("metric");
    QTest::addColumn<QString>("imperial");
    QTest::newRow("below") << 49.99 << Result::Plausible << QStringLiteral("%L1 m").arg(49.99, 0, 'f', 2) << QStringLiteral("%L1 ft").arg(164.01, 0, 'f', 2);
    QTest::newRow("at-limit") << 50. << Result::Plausible << QStringLiteral("%L1 m").arg(50., 0, 'f', 2) << QStringLiteral("%L1 ft").arg(164.04, 0, 'f', 2);
    QTest::newRow("above") << 50.01 << Result::Implausible << QStringLiteral("%L1 m").arg(50.01, 0, 'f', 2) << QStringLiteral("%L1 ft").arg(164.07, 0, 'f', 2);
    QTest::newRow("rounds-to-limit") << 50.0001 << Result::Implausible << QStringLiteral("over %L1 m").arg(50., 0, 'f', 2) << QStringLiteral("over %L1 ft").arg(164.04, 0, 'f', 2);
}

void GPSReceiverTest::_fixedBaseDistance()
{
    QFETCH(double, meters);
    QFETCH(GPSFixedBaseCheck::Result, result);
    QFETCH(QString, metric);
    QFETCH(QString, imperial);
    auto* const units = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    const GPSReceiverMessages::ReceiverStatus status{
        .configured = true, .baseMode = static_cast<int>(BaseModeDefinition::Mode::BaseFixed), .fixedCheck = GPSFixedBaseCheck{result, meters}};
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    QVERIFY(GPSReceiverMessages::receiverStatus(status).contains(metric));
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QVERIFY(GPSReceiverMessages::receiverStatus(status).contains(imperial));
}

void GPSReceiverTest::_fixedBasePositionIsGcsPosition()
{
    PositionManager positions;
    ScriptedGPSReceiver harness(nullptr, {.positions = &positions});
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration();
    configuration.base.mode = GPSBaseStationConfig::Fixed{.position = {.latitudeDegrees = 47.5, .longitudeDegrees = 8.25, .altitudeMeters = 480.0f}, .accuracyMeters = 0.0f};
    QVERIFY(connectOverTcp(receiver, configuration));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    QCOMPARE(receiver.statusText(), GPSReceiver::tr("Waiting for a valid base position before forwarding corrections."));
    // Until the receiver reports both heights, the geoid model gives the one above mean sea level.
    const QGeoCoordinate modelled(47.5, 8.25, 480 - geoidHeight(QGeoCoordinate(47.5, 8.25)).value_or(qQNaN()));
    // Fixed-mode receivers report only a time fix.
    worker->position(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(positions.selectedSource(), PositionManager::SelectedSource::Receiver);
    QCOMPARE(positions.gcsPosition(), modelled);
    QCOMPARE(positions.gcsPositionHorizontalAccuracy(), 0.01);
    const auto remoteId = receiver.acceptedPositionObservation(GPSObservation::PositionUse::RemoteID);
    QVERIFY(remoteId);
    QCOMPARE(remoteId->altitudeDatum, GPSAltitudeDatum::Ellipsoid);
    QCOMPARE(remoteId->position.coordinate().altitude(), 480.0);
    const auto gga = receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga);
    QVERIFY(gga);
    QCOMPARE(gga->altitudeMslMeters(), std::optional(modelled.altitude()));

    // The receiver's own heights give the base's height above mean sea level, but not where it has no position yet.
    GPSPositionReport timeOnly = fixReport(GPSFixQuality::NoFix);
    timeOnly.navigation.latitudeDegrees = 0;
    timeOnly.navigation.longitudeDegrees = 0;
    timeOnly.navigation.altitudeEllipsoidMeters = 0;
    timeOnly.navigation.altitudeMslMeters = -17;
    worker->position(timeOnly);
    QCOMPARE(positions.gcsPosition(), modelled);
    timeOnly.navigation.latitudeDegrees = 47.5001;
    timeOnly.navigation.longitudeDegrees = 8.25;
    timeOnly.navigation.altitudeEllipsoidMeters = 483;
    timeOnly.navigation.altitudeMslMeters = 435;
    QSignalSpy moves(&positions, &PositionManager::gcsPositionChanged);
    worker->position(timeOnly);
    QCOMPARE(positions.gcsPosition(), QGeoCoordinate(47.5, 8.25, 432));
    const auto motion = receiver.acceptedPositionObservation(GPSObservation::PositionUse::Motion);
    QVERIFY(motion);
    QCOMPARE(motion->altitudeMslMeters(), std::optional<double>(432));
    QCOMPARE(receiver.acceptedPositionObservation(GPSObservation::PositionUse::RemoteID)->position.coordinate().altitude(), 480.0);
    timeOnly.navigation.altitudeMslMeters = 434.999;
    worker->position(timeOnly);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(gpsFixQualityFromValue(receiver.facts()->fixType()->rawValue().toInt()), GPSFixQuality::NoFix);
    worker->survey({.valid = true});
    QCOMPARE(receiver.statusText(), GPSReceiver::tr("Fixed position"));
    receiver.disconnectReceiver();
    QVERIFY(!positions.gcsPosition().isValid());
}

void GPSReceiverTest::_surveyedBasePositionIsGcsPosition()
{
    PositionManager positions;
    ScriptedGPSReceiver harness(nullptr, {.positions = &positions});
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration();
    configuration.base.mode = GPSBaseStationConfig::SurveyIn{.accuracyMeters = 2.0, .duration = std::chrono::seconds{180}};
    QVERIFY(connectOverTcp(receiver, configuration));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    const auto deliver = [&](const GPSPositionReport& report) { worker->position(report); };
    GPSPositionReport navigating = fixReport(GPSFixQuality::Fix3D);
    navigating.navigation.latitudeDegrees = 10;
    navigating.navigation.longitudeDegrees = 20;
    navigating.navigation.horizontalAccuracyMeters = 3;
    worker->ready();
    deliver(navigating);
    QCOMPARE(positions.gcsPosition().latitude(), 10.0);

    GPSSurveyReport survey;
    const QGeoCoordinate surveyed(11, 21, 400 - geoidHeight(QGeoCoordinate(11, 21)).value_or(qQNaN()));
    survey.active = false;
    survey.valid = true;
    survey.position = {.latitudeDegrees = 11, .longitudeDegrees = 21, .altitudeMeters = 400};
    survey.meanAccuracyMeters = 1.5;
    worker->survey(survey);
    deliver(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(positions.gcsPosition(), surveyed);
    QCOMPARE(positions.gcsPositionHorizontalAccuracy(), 1.5);

    survey.meanAccuracyMeters.reset();
    worker->survey(survey);
    deliver(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(positions.gcsPositionHorizontalAccuracy(), 2.0);

    // A restarted survey can retain the previous valid bit. Stop using its base position immediately.
    survey.active = true;
    survey.meanAccuracyMeters = 1.5;
    worker->survey(survey);
    deliver(fixReport(GPSFixQuality::NoFix));
    QVERIFY(!positions.gcsPosition().isValid());
    QVERIFY(!receiver.facts()->canSaveCurrentBasePosition());
    QVERIFY(!receiver.facts()->surveyPosition().isValid());
    deliver(navigating);
    QCOMPARE(positions.gcsPosition(), QGeoCoordinate(10, 20));
    survey.active = false;
    worker->survey(survey);
    deliver(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(positions.gcsPosition(), surveyed);

    survey.valid = false;
    survey.active = true;
    worker->survey(survey);
    deliver(fixReport(GPSFixQuality::NoFix));
    QVERIFY(!positions.gcsPosition().isValid());
}

void GPSReceiverTest::_retiredWorkerCannotUpdateReplacement()
{
    GPSCorrectionManager corrections;
    GPSReceiver receiver(nullptr, nullptr, {.corrections = &corrections});
    BlockedTransportGate firstGate;
    BlockedTransportGate secondGate;
    int workers = 0;
    receiver.setWorkerFactory([&](GPSReceiverWorker::TransportFactory, GPSType type, const GPSReceiverConfig& config, QObject* parent) {
        return new GPSReceiverWorker((workers++ == 0 ? firstGate : secondGate).factory(), type, config, parent);
    });
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    const QString instance = QStringLiteral("tcp:rtk.test:2101");
    QVERIFY(connectOverTcp(receiver));
    QTRY_VERIFY_WITH_TIMEOUT(firstGate.entered(), TestTimeout::mediumMs());
    QPointer<GPSReceiverWorker> first = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(first);
    GPSReceiverFactGroup& facts = *receiver.facts();
    QVERIFY(!receiver.facts()->telemetryAvailable());
    emit first->receiverReady();
    GPSSurveyReport survey{};
    survey.valid = true;
    survey.position = {.latitudeDegrees = 47, .longitudeDegrees = 8, .altitudeMeters = 500};
    survey.duration = std::chrono::seconds(4294967295LL);
    survey.meanAccuracyMeters = 1.5;
    emit first->surveyInStatusUpdated(survey);
    GPSSatelliteReport satellites;
    satellites.timestampUs = 1;
    satellites.inView = 2;
    satellites.used = 7;
    emit first->satelliteInfoUpdated(satellites);
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::shortMs());
    QVERIFY(facts.valid()->rawValue().toBool());
    QVERIFY(facts.canSaveCurrentBasePosition());
    QCOMPARE(facts.currentDuration()->rawValue().toLongLong(), 4294967295LL);
    QCOMPARE(solution(facts), (Solution{.inView = 2, .used = 7}));
    const auto frame = GPSTest::rtcmMessage(1005);
    emit first->rtcmDataReceived(frame, GPSTest::nowMs());
    QTRY_COMPARE_WITH_TIMEOUT(routed.size(), 1, TestTimeout::shortMs());
    QCOMPARE(routed[0], frame);
    QTRY_COMPARE_WITH_TIMEOUT(corrections.selectedStream().instanceId, instance, TestTimeout::shortMs());
    QCOMPARE(corrections.selectedStream().source, static_cast<int>(GPSCorrectionSettings::LocalReceiver));
    // Retirement must reject callbacks already in the GUI queue.
    satellites.used = 12;
    emit first->rtcmDataReceived(frame, GPSTest::nowMs());
    emit first->surveyInStatusUpdated(survey);
    emit first->satelliteInfoUpdated(satellites);
    emit first->positionUpdated(fixReport(GPSFixQuality::Unknown));
    emit first->receiverReady();
    emit first->connectionError(GPSConnectionError::ConfigFailed, QStringLiteral("Retired receiver configuration failure"));
    emit first->connectionError(GPSConnectionError::DeviceError);
    // Replacing the connection retires the first worker.
    receiver.disconnectReceiver();
    QVERIFY(connectOverTcp(receiver));
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QVERIFY(!facts.valid()->rawValue().toBool());
    QVERIFY(!facts.active()->rawValue().toBool());
    QVERIFY(!facts.currentBasePosition());
    QVERIFY(qIsNaN(facts.currentAccuracy()->rawValue().toDouble()));
    QCOMPARE(facts.currentDuration()->rawValue().toLongLong(), 0);
    QCOMPARE(solution(facts), Solution{});
    QTRY_VERIFY_WITH_TIMEOUT(secondGate.entered(), TestTimeout::mediumMs());
    deliverQueuedCalls();
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QCOMPARE(solution(facts), Solution{});
    QVERIFY(receiver.errorMessage().isEmpty());
    QCOMPARE(routed.size(), 1);
    auto* activeWorker = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(activeWorker);
    emit activeWorker->receiverReady();
    const auto receivedAtMs = GPSTest::nowMs() - 10;
    emit activeWorker->rtcmDataReceived(frame, receivedAtMs);
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::shortMs());
    QCOMPARE(routed.size(), 2);
    QCOMPARE(routed[1], frame);
    QTRY_COMPARE_WITH_TIMEOUT(corrections.selectedStream().instanceId, instance, TestTimeout::shortMs());
    firstGate.release();
    QTRY_VERIFY_WITH_TIMEOUT(first.isNull(), TestTimeout::mediumMs());
    QVERIFY(firstGate.sawCancellation());
    QVERIFY(receiver.facts()->telemetryAvailable());

    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("GPS device error, connection lost")));
    const QPointer<GPSReceiverWorker> second = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(second);
    emit second->connectionError(GPSConnectionError::DeviceError);
    emit second->rtcmDataReceived(frame, GPSTest::nowMs());
    emit second->receiverReady();
    emit second->surveyInStatusUpdated(survey);
    emit second->satelliteInfoUpdated(satellites);
    deliverQueuedCalls();
    verifyExpectedLogMessage();
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QCOMPARE(facts.currentDuration()->rawValue().toLongLong(), 0);
    QCOMPARE(solution(facts), Solution{});
    QTRY_COMPARE_WITH_TIMEOUT(corrections.state(), GPSCorrectionManager::State::Inactive, TestTimeout::shortMs());
    QCOMPARE(routed.size(), 2);

    secondGate.release();
    QTRY_VERIFY_WITH_TIMEOUT(second.isNull(), TestTimeout::mediumMs());
    QVERIFY(secondGate.sawCancellation());
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Inactive);
}

void GPSReceiverTest::_workerCanOutliveManager()
{
    auto receiver = std::make_unique<GPSReceiver>();
    BlockedTransportGate gate;
    receiver->setWorkerFactory(workerFactory(gate.factory()));
    QVERIFY(connectOverTcp(*receiver));
    QTRY_VERIFY_WITH_TIMEOUT(gate.entered(), TestTimeout::mediumMs());
    QPointer<GPSReceiverWorker> worker = receiver->findChild<GPSReceiverWorker*>();
    QVERIFY(worker);
    emit worker->receiverReady();
    QTRY_VERIFY_WITH_TIMEOUT(receiver->facts()->telemetryAvailable(), TestTimeout::shortMs());
    receiver.reset();
    QVERIFY(worker);
    QVERIFY(!worker->parent());
    gate.release();
    QTRY_VERIFY_WITH_TIMEOUT(worker.isNull(), TestTimeout::mediumMs());
    QVERIFY(gate.sawCancellation());
}

void GPSReceiverTest::_shutdownJoinsRetiredWorkers_data()
{
    QTest::addColumn<bool>("cooperative");
    QTest::newRow("cooperative") << true;
    QTest::newRow("stuck") << false;
}

void GPSReceiverTest::_shutdownJoinsRetiredWorkers()
{
    QFETCH(bool, cooperative);
    BlockedTransportGate gate;
    const GPSReceiverWorker::TransportFactory waitForStop = [](GPSCancelToken cancelToken) {
        QSemaphore stopped;
        const GPSCancelCallback wake(cancelToken, [&stopped] { stopped.release(); });
        stopped.acquire();
        return std::unique_ptr<GPSTransport>{};
    };
    GPSReceiver receiver;
    receiver.setWorkerFactory(workerFactory(waitForStop));
    QVERIFY(connectOverTcp(receiver));
    const QPointer<GPSReceiverWorker> retired = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(retired);
    // A disconnect leaves the worker to finish on its own.
    receiver.disconnectReceiver();
    QVERIFY(retired);
    receiver.setWorkerFactory(workerFactory(cooperative ? waitForStop : gate.factory()));
    QVERIFY(receiver.connectReceiver());
    const QPointer<GPSReceiverWorker> active = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(active && active != retired);
    if (!cooperative) {
        QVERIFY(gate.waitEntered(TestTimeout::mediumMs()));
        expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("worker did not stop within")));
    }

    // At application exit no event loop deletes finished workers, so shutdown joins them without one.
    receiver.shutdown();
    QVERIFY(retired.isNull());
    if (cooperative) {
        QVERIFY(active.isNull());
        return;
    }
    verifyExpectedLogMessage();
    QVERIFY(active);
    gate.release();
    QTRY_VERIFY_WITH_TIMEOUT(active.isNull(), TestTimeout::mediumMs());
}

void GPSReceiverTest::_scriptedWorkerLifetime_data()
{
    QTest::addColumn<bool>("receiverFirst");
    QTest::newRow("receiver-first") << true;
    QTest::newRow("factory-first") << false;
}

void GPSReceiverTest::_scriptedWorkerLifetime()
{
    QFETCH(bool, receiverFirst);
    auto factory = std::make_unique<ScriptedReceiverWorkerFactory>();
    auto receiver = std::make_unique<GPSReceiver>();
    receiver->setWorkerFactory(factory->workerFactory());
    QVERIFY(connectOverTcp(*receiver));
    QPointer<ScriptedReceiverWorker> retired = factory->current();
    receiver->disconnectReceiver();
    QVERIFY(receiver->connectReceiver());
    QPointer<ScriptedReceiverWorker> active = factory->current();
    QVERIFY(retired && active && retired != active);
    if (receiverFirst) {
        receiver.reset();
        factory.reset();
    } else {
        factory.reset();
        QVERIFY(retired && active);
        receiver.reset();
    }
    QVERIFY(retired.isNull());
    QVERIFY(active.isNull());
}

void GPSReceiverTest::_receiverCorrectionLoss()
{
    CorrectionFixture fixture(std::nullopt);
    fixture.links.first().vehicles = {{1, true}};
    ScriptedGPSReceiver harness(&fixture.scheduler, {.corrections = &fixture.corrections});
    const auto connectAndSend = [&] {
        QVERIFY(connectOverTcp(harness.receiver));
        auto* worker = harness.workers.current();
        QVERIFY(worker);
        worker->rtcm(rtcmMsmFrame(1077, 9), fixture.scheduler.nowMs());
        QVERIFY(advanceTick(fixture.scheduler));
        QCOMPARE(fixture.corrections.state(), GPSCorrectionManager::State::Fresh);
    };
    connectAndSend();
    QVERIFY(harness.workers.current());
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("GPS device error, connection lost")));
    harness.workers.current()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown, QStringList{QStringLiteral("RTK correction stream stopped for vehicle 1.")});

    connectAndSend();
    QCOMPARE(fixture.spoken.size(), 2);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
    harness.receiver.disconnectReceiver();
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown.size(), 1);
    QCOMPARE(fixture.spoken.size(), 2);
}

void GPSReceiverTest::_receiverFramesAreValidated_data()
{
    // The receiver's stream demultiplexer drops frames that fail their CRC; RTCMConformanceTest covers that.
    QTest::addColumn<bool>("expired");
    QTest::newRow("valid") << false;
    QTest::newRow("expired-before-dequeue") << true;
}

void GPSReceiverTest::_receiverFramesAreValidated()
{
    QFETCH(bool, expired);
    const auto frame = GPSTest::rtcmMessage(1005);
    GPSCorrectionManager corrections;
    ScriptedGPSReceiver harness(nullptr, {.corrections = &corrections});
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    const auto receivedAtMs = GPSTest::nowMs() - (expired ? GPSCorrectionSelector::FRESHNESS_TIMEOUT.count() : 0);
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    worker->rtcm(frame, receivedAtMs);
    QCOMPARE(routed.size(), expired ? 0 : 1);
    if (!routed.isEmpty()) {
        QCOMPARE(routed[0], frame);
    }
}

void GPSReceiverTest::_udpPositionOnlyReceiver_data()
{
    QTest::addColumn<QByteArray>("position");
    QTest::addColumn<GPSFixQuality>("quality");
    QTest::newRow("gga") << QByteArray("$GPGGA,092750.000,5321.6802,N,00630.3372,W,1,8,1.03,61.7,M,55.2,M,,") << GPSFixQuality::Fix3D;
    QTest::newRow("gns") << QByteArray("$GNGNS,092750.000,5321.6802,N,00630.3372,W,NFR,8,1.03,61.7,55.2,,,V") << GPSFixQuality::RTKFixed;
}

void GPSReceiverTest::_udpPositionOnlyReceiver()
{
    QFETCH(QByteArray, position);
    QFETCH(GPSFixQuality, quality);
    GPSCorrectionManager corrections;
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    GPSReceiver receiver(nullptr, nullptr, {.corrections = &corrections});
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.receiverRole = RTKSettings::Passive;
    configuration.forwardReceiverRtcm = false;
    configuration.connectionType = RTKSettings::Udp;
    int failures = 0;
    const quint16 port = bindUnusedUdpPort(
        [&](quint16 candidate) {
            configuration.udpPort = candidate;
            receiver.setConfiguration(configuration);
            const auto settled = [&receiver] { return receiver.facts()->telemetryAvailable() || !receiver.hasReceiver(); };
            return receiver.connectReceiver() && UnitTest::waitForCondition(settled, TestTimeout::mediumMs(), QStringLiteral("receiver settled")) &&
                receiver.facts()->telemetryAvailable();
        },
        failures);
    if (failures > 0) {
        // Another process took a probed port before the worker bound it; the next port was tried.
        ignoreLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Failed to open GPS receiver transport")));
        ignoreLogMessage("GPS.Transport.UDPGPSTransport", QtWarningMsg, QRegularExpression(QStringLiteral("^Cannot listen for receiver data on UDP port")));
    }
    QVERIFY(port);
    QCOMPARE(receiver.activeRole(), RTKSettings::Passive);
    QVERIFY(!receiver.forwardingCorrections());
    QCOMPARE(receiver.activeEndpoint(), GPSReceiver::tr("UDP port %1").arg(port));
    // A silent position-only link waits for data instead of reconnecting.
    auto* worker = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(worker);
    QVERIFY(!worker->_endsWhenIdle);

    QByteArray stream;
    for (const QByteArray& body : {QByteArray("$GPRMC,092750.000,A,5321.6802,N,00630.3372,W,0.02,31.66,280511,,,A"), QByteArray("$GPGST,092750.000,1,1,1,0,1,1,2"), position}) {
        stream += NMEAUtils::repairChecksum(body);
    }
    stream += GPSTest::rtcmMessage(1005, 20);
    QUdpSocket sender;
    QCOMPARE(sender.writeDatagram(stream, QHostAddress::LocalHost, port), stream.size());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation), TestTimeout::mediumMs());
    const auto observation = receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga);
    QVERIFY(observation);
    QCOMPARE(observation->altitudeDatum, GPSAltitudeDatum::MeanSeaLevel);
    QCOMPARE(observation->fixQuality, quality);
    QCOMPARE(observation->position.coordinate().altitude(), 61.7);
    QVERIFY(observation->altitudeEllipsoidMeters);
    QCOMPARE(*observation->altitudeEllipsoidMeters, 116.9);
    QCOMPARE(observation->satellitesUsed, std::optional<int>(8));
    if (position.startsWith("$GPGGA")) {
        const auto revision = receiver._positionHealth->observationRevision();
        const auto combined = nmeaBytes("GNGNS,092750.000,5321.6802,N,00630.3372,W,AA,14,1.03,61.7,55.2,,");
        QCOMPARE(sender.writeDatagram(combined, QHostAddress::LocalHost, port), combined.size());
        QTRY_COMPARE_WITH_TIMEOUT(receiver.facts()->numSatellitesUsed()->rawValue().toInt(), 14, TestTimeout::mediumMs());
        QCOMPARE(receiver._positionHealth->observationRevision(), revision);
        const auto updated = receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga);
        QVERIFY(updated);
        QCOMPARE(updated->monotonicTimestampUs, observation->monotonicTimestampUs);
        QCOMPARE(updated->satellitesUsed, std::optional<int>(14));

        using Source = NTRIPGgaReporter::PositionSource;
        MockNTRIPTransport transport;
        NTRIPGgaReporter reporter;
        reporter.configure({Source::RTKReceiver});
        reporter.setPositionProvider(Source::RTKReceiver, [&receiver]() { return receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga); });
        reporter.start(&transport);
        QCOMPARE(transport.sentNmea.size(), 1);
        QCOMPARE(transport.sentNmea.first().split(',').at(NMEA::Field::GGA_SATELLITES_USED), QByteArray("14"));
    }
    // Position-only receivers never contribute corrections.
    QVERIFY(routed.isEmpty());
    receiver.disconnectReceiver();
    QVERIFY(!receiver.hasReceiver());
}

void GPSReceiverTest::_passiveForwardingRegistersCorrections_data()
{
    QTest::addColumn<bool>("forward");
    QTest::newRow("forward") << true;
    QTest::newRow("position-only") << false;
}

void GPSReceiverTest::_passiveForwardingRegistersCorrections()
{
    QFETCH(bool, forward);
    GPSCorrectionManager corrections;
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    ScriptedGPSReceiver harness(nullptr, {.corrections = &corrections});
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.forwardReceiverRtcm = forward;
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeRole(), RTKSettings::Passive);
    QCOMPARE(receiver.forwardingCorrections(), forward);
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    QCOMPARE(receiver.statusText(), forward ? GPSReceiver::tr("Passive receiver connected; forwarding its RTCM") : GPSReceiver::tr("Passive receiver connected; position only"));
    worker->rtcm(GPSTest::rtcmMessage(1005, 20), GPSTest::nowMs());
    deliverQueuedCalls();
    QCOMPARE(routed.isEmpty(), !forward);
    // A receiver left set up as a base supplies its corrections, but not a position that follows it.
    auto held = fixReport(GPSFixQuality::Static);
    held.navigation.latitudeDegrees = 47;
    held.navigation.longitudeDegrees = 8;
    held.navigation.horizontalAccuracyMeters = 1;
    worker->position(held);
    QCOMPARE(receiver.summaryLabel(), GPSReceiver::tr("Static"));
    QCOMPARE(receiver.statusText().contains(QStringLiteral("still set up as a base")), !forward);
    QCOMPARE(receiver.acceptedPositionObservation(GPSObservation::PositionUse::Motion).has_value(), forward);
}

void GPSReceiverTest::_receivesSelectedCorrections_data()
{
    QTest::addColumn<bool>("passive");
    QTest::addColumn<bool>("send");
    QTest::addColumn<RTKSettings::ConnectionType>("connection");
    QTest::newRow("passive") << true << true << RTKSettings::Tcp;
    QTest::newRow("off") << true << false << RTKSettings::Tcp;
    QTest::newRow("receive-only-link") << true << true << RTKSettings::Udp;
    QTest::newRow("base") << false << true << RTKSettings::Tcp;
}

void GPSReceiverTest::_receivesSelectedCorrections()
{
    QFETCH(bool, passive);
    QFETCH(bool, send);
    QFETCH(RTKSettings::ConnectionType, connection);
    GPSCorrectionManager corrections;
    ScriptedGPSReceiver harness(nullptr, {.corrections = &corrections});
    auto configuration = passive ? receiverConfiguration(kPassiveManufacturer) : receiverConfiguration();
    useTcp(configuration);
    configuration.connectionType = connection;
    configuration.udpPort = 14401;
    configuration.sendCorrections = send;
    configuration.forwardReceiverRtcm = true;
    harness.receiver.setConfiguration(configuration);
    QVERIFY(harness.receiver.connectReceiver());
    auto* const worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    QSignalSpy sent(worker, &GPSReceiverWorker::correctionQueued);
    const auto frame = GPSTest::rtcmMessage(1005, 20);
    {
        const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster"));
        ntrip->submit(frame, GPSTest::nowMs() - 1000);
    }
    const bool expected = passive && send && connection == RTKSettings::Tcp;
    QCOMPARE(sent.size(), expected ? 1 : 0);
    if (expected) {
        QCOMPARE(sent.first().first().toByteArray(), frame);
        const auto deadline = sent.first().at(1).value<QDeadlineTimer>();
        QVERIFY(!deadline.isForever());
        QVERIFY(deadline.remainingTime() <= GPSCorrectionSelector::FRESHNESS_TIMEOUT.count() - 1000);
    }

    // Its own output goes to vehicles only.
    QList<QByteArray> routed;
    captureVehiclePackets(corrections, routed);
    worker->rtcm(frame, GPSTest::nowMs());
    QCOMPARE(routed.size(), 1);
    QCOMPARE(sent.size(), expected ? 1 : 0);
}

void GPSReceiverTest::_passiveInputStatus_data()
{
    QTest::addColumn<GPSInputProblem>("problem");
    // The protocol the input carries, as a GPSType, or -1 before one is identified.
    QTest::addColumn<int>("protocol");
    QTest::addColumn<bool>("forward");
    QTest::addColumn<QString>("detected");
    QTest::addColumn<QString>("message");
    constexpr int none = -1;
    QTest::newRow("no-data") << GPSInputProblem::NoData << none << true << QString()
                             << QStringLiteral(
                                    "No data from the receiver on rtk.test:2101. Check the device and "
                                    "that no other program is using it.");
    QTest::newRow("not-gnss") << GPSInputProblem::NotGNSS << none << true << QString() << QStringLiteral("Receiving data that isn't GNSS output. Check the device and baud rate.");
    QTest::newRow("ubx") << GPSInputProblem::NoPositions << static_cast<int>(GPSType::ublox) << true << QStringLiteral("u-blox (UBX)")
                         << QStringLiteral(
                                "Receiving u-blox UBX data without position messages. Enable NAV-PVT or "
                                "NMEA output.");
    QTest::newRow("sbf") << GPSInputProblem::NoPositions << static_cast<int>(GPSType::septentrio) << true << QStringLiteral("Septentrio (SBF)")
                         << QStringLiteral(
                                "Receiving Septentrio SBF data without position messages. Enable "
                                "PVTGeodetic or NMEA output.");
    QTest::newRow("nmea") << GPSInputProblem::NoPositions << static_cast<int>(GPSType::passive) << true << QStringLiteral("NMEA")
                          << QStringLiteral("Receiving NMEA data without position messages. Enable GGA or GNS output.");
    QTest::newRow("corrections-forwarded") << GPSInputProblem::CorrectionsOnly << none << true << QString() << QString();
    QTest::newRow("corrections-dropped") << GPSInputProblem::CorrectionsOnly << none << false << QString()
                                         << QStringLiteral(
                                                "Receiving RTCM corrections without position messages. "
                                                "Turn on Forward receiver RTCM to send them to vehicles.");
}

void GPSReceiverTest::_passiveInputStatus()
{
    QFETCH(GPSInputProblem, problem);
    QFETCH(int, protocol);
    QFETCH(bool, forward);
    QFETCH(QString, detected);
    QFETCH(QString, message);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.forwardReceiverRtcm = forward;
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready();
    if (problem == GPSInputProblem::CorrectionsOnly) {
        worker->detected(GPSType::ublox);
        QCOMPARE(receiver.detectedReceiver(), QStringLiteral("u-blox (UBX)"));
        worker->inputDiscontinuity();
        deliverQueuedCalls();
        QVERIFY(receiver.connectionReport().contains(GPSReceiver::tr("Receiver type: %1").arg(GPSReceiver::tr("Passive"))));
    }
    if (protocol >= 0) {
        worker->detected(static_cast<GPSType>(protocol));
    }
    // The identified protocol is shown, while the passive family's settings stay in effect.
    QCOMPARE(receiver.detectedReceiver(), detected);
    QCOMPARE(receiver._activeManufacturer(), kPassiveManufacturer);
    QSignalSpy errors(&receiver, &GPSReceiver::errorMessageChanged);
    worker->input(problem);
    QCOMPARE(receiver.errorMessage(), message);
    QCOMPARE(errors.size(), message.isEmpty() ? 0 : 1);
    QVERIFY(receiver.facts()->telemetryAvailable() && receiver.hasReceiver());
    worker->input(GPSInputProblem::None);
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(receiver.facts()->telemetryAvailable());
}

void GPSReceiverTest::_canSetUpPosition_data()
{
    QTest::addColumn<GPSInputProblem>("problem");
    QTest::addColumn<GPSFixQuality>("fix");
    QTest::addColumn<GPSType>("protocol");
    QTest::addColumn<bool>("forward");
    QTest::addColumn<RTKSettings::ConnectionType>("connection");
    QTest::addColumn<bool>("expected");
    const auto row = [](const char* name, GPSInputProblem problem, GPSFixQuality fix, GPSType protocol, bool forward, RTKSettings::ConnectionType connection, bool expected) {
        QTest::newRow(name) << problem << fix << protocol << forward << connection << expected;
    };
    using Problem = GPSInputProblem;
    using Fix = GPSFixQuality;
    row("held-position", Problem::None, Fix::Static, GPSType::ublox, false, RTKSettings::Tcp, true);
    row("no-position", Problem::NoPositions, Fix::Unknown, GPSType::ublox, false, RTKSettings::Tcp, true);
    row("silent", Problem::NoData, Fix::Unknown, GPSType::passive, false, RTKSettings::Tcp, true);
    row("working", Problem::None, Fix::Fix3D, GPSType::ublox, false, RTKSettings::Tcp, false);
    row("not-gnss", Problem::NotGNSS, Fix::Unknown, GPSType::passive, false, RTKSettings::Tcp, false);
    row("septentrio", Problem::NoPositions, Fix::Unknown, GPSType::septentrio, false, RTKSettings::Tcp, false);
    // It may be a base on purpose.
    row("forwarding-base", Problem::None, Fix::Static, GPSType::ublox, true, RTKSettings::Tcp, false);
    row("udp-only-receives", Problem::None, Fix::Static, GPSType::ublox, false, RTKSettings::Udp, false);
}

void GPSReceiverTest::_canSetUpPosition()
{
    QFETCH(GPSInputProblem, problem);
    QFETCH(GPSFixQuality, fix);
    QFETCH(GPSType, protocol);
    QFETCH(bool, forward);
    QFETCH(RTKSettings::ConnectionType, connection);
    QFETCH(bool, expected);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.forwardReceiverRtcm = forward;
    useTcp(configuration);
    configuration.connectionType = connection;
    configuration.udpPort = 2947;
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    auto* const worker = harness.workers.current();
    worker->ready();
    worker->detected(protocol);
    if (fix != GPSFixQuality::Unknown) {
        worker->position(fixReport(fix));
    }
    worker->input(problem);
    QCOMPARE(receiver.canSetUpPosition(), expected);
    QCOMPARE(receiver.setUpPosition(), expected);
    QCOMPARE(worker->stopped(), expected);
}

void GPSReceiverTest::_restartWaitsForEndedSessions()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto& workers = harness.workers;
    QVERIFY(connectOverTcp(receiver));
    // The user disconnects, and the restart comes while that session still holds the connection.
    receiver.disconnectReceiver();
    QVERIFY(!receiver.canDisconnect());
    receiver.restart();
    QCOMPARE(workers.count(), 1);
    QVERIFY(receiver.canDisconnect());
    receiver.disconnectReceiver();
    QVERIFY(!receiver.canDisconnect());

    receiver.restart();
    workers.finishRetired();
    QTRY_COMPARE_WITH_TIMEOUT(workers.count(), 2, TestTimeout::shortMs());
    QVERIFY(receiver.hasReceiver());
}

void GPSReceiverTest::_setsUpPositionOnce()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.forwardReceiverRtcm = false;
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    auto& workers = harness.workers;
    QVERIFY(receiver.connectReceiver());
    QVERIFY(!workers.current()->capturedConfig().setUpPosition);
    workers.current()->ready();
    workers.current()->input(GPSInputProblem::NoData);

    // The new session waits until the old one has released the connection.
    QVERIFY(receiver.setUpPosition());
    QCOMPARE(workers.count(), 1);
    workers.finishRetired();
    QTRY_COMPARE_WITH_TIMEOUT(workers.count(), 2, TestTimeout::shortMs());
    QCOMPARE(workers.current()->type(), GPSType::passive);
    QVERIFY(workers.current()->capturedConfig().setUpPosition);
    workers.current()->opened();
    QCOMPARE(receiver.statusText(), QStringLiteral("Configuring receiver..."));

    // The reason it failed stays next to the input problem, until the receiver reports a position.
    workers.current()->positionSetup(QStringLiteral("No u-blox receiver answered at 38400 baud"));
    workers.current()->ready();
    workers.current()->input(GPSInputProblem::NoData);
    QVERIFY(receiver.errorMessage().startsWith(QStringLiteral("Could not set up the receiver to report its position: No u-blox receiver answered at 38400 baud.\n")));
    GPSPositionReport fix;
    fix.navigation.fixType = GPSFixQuality::Fix3D;
    workers.current()->position(fix);
    QVERIFY(!receiver.errorMessage().contains(QStringLiteral("Could not set up")));
    workers.current()->input(GPSInputProblem::None);
    QVERIFY(receiver.errorMessage().isEmpty());

    // Connecting again only listens.
    receiver.disconnectReceiver();
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(workers.count(), 3);
    QVERIFY(!workers.current()->capturedConfig().setUpPosition);
}

void GPSReceiverTest::_openFailureNamesCause()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.autoConnect = false;
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    GPSReceiverFactGroup& facts = *receiver.facts();
    QSignalSpy connected(&facts, &FactGroup::telemetryAvailableChanged);
    QVERIFY(receiver.connectReceiver());
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open GPS receiver transport")));
    harness.workers.current()->fail(GPSConnectionError::OpenFailed, QStringLiteral("Connection refused"));
    verifyExpectedLogMessage();
    QCOMPARE(receiver.errorMessage(), QStringLiteral("Failed to open the receiver: Connection refused."));
    // A receiver that never opened was never connected.
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QVERIFY(connected.isEmpty());
}

#ifndef QGC_NO_SERIAL_LINK

void GPSReceiverTest::_serialPortEntries()
{
    // A u-blox receiver, a flight controller connected as a vehicle, a debug probe, a radio the board list names,
    // and a port without USB identity.
    TestSerialPorts serial({
        {.systemLocation = QStringLiteral("/dev/ttyACM0"),
         .portName = QStringLiteral("ttyACM0"),
         .boardType = QGCSerialPortInfo::BoardTypeRTKGPS,
         .boardName = QStringLiteral("U-blox RTK GPS"),
         .physicalDeviceId = QStringLiteral("/sys/devices/pci0000:00/usb3/3-9.3"),
         .description = QStringLiteral("u-blox GNSS receiver")},
        {.systemLocation = QStringLiteral("/dev/ttyACM1"),
         .portName = QStringLiteral("ttyACM1"),
         .boardType = QGCSerialPortInfo::BoardTypePixhawk,
         .boardName = QStringLiteral("CubeOrange"),
         .description = QStringLiteral("CubeOrange+")},
        {.systemLocation = QStringLiteral("/dev/ttyACM2"), .portName = QStringLiteral("ttyACM2"), .boardName = {}, .description = QStringLiteral("STLINK-V3")},
        {.systemLocation = QStringLiteral("/dev/ttyUSB0"),
         .portName = QStringLiteral("ttyUSB0"),
         .boardType = QGCSerialPortInfo::BoardTypeSiKRadio,
         .boardName = QStringLiteral("SiK Radio")},
        serialPort(QStringLiteral("/dev/ttyS0")),
    });
    const auto forget = qScopeGuard([] {
        QSettings().remove(QStringLiteral("GPS/BaseReceiver"));
        QSettings().remove(QStringLiteral("GPS/Detection"));
    });
    ScriptedGPSReceiver harness(nullptr, {.serialPorts = &serial.manager});
    GPSReceiver& receiver = harness.receiver;
    auto configuration = serialConfiguration(kPassiveManufacturer, QStringLiteral("/dev/ttyACM0"), 115200);
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    auto vehicleLink = serial.manager.reservePort(QStringLiteral("/dev/ttyACM1"));
    QVERIFY(vehicleLink);
    QSignalSpy changes(&receiver, &GPSReceiver::serialPortEntriesChanged);
    serial.manager.rescan();
    QCOMPARE(changes.size(), 1);
    QVERIFY(receiver.connectReceiver());
    QVERIFY(serial.manager.isPortReserved(QStringLiteral("/dev/ttyACM0")));
    const auto entries = [&receiver](QString GPSSerialPortEntry::* field) {
        QStringList values;
        for (const GPSSerialPortEntry& entry : receiver.serialPortEntries()) {
            values.append(entry.*field);
        }
        return values;
    };
    // The picker shows the device's name and path, and stores the path.
    QCOMPARE(entries(&GPSSerialPortEntry::label),
             (QStringList{
                 QStringLiteral("u-blox GNSS receiver – /dev/ttyACM0 (USB 3-9.3)"),
                 QStringLiteral("CubeOrange+ – /dev/ttyACM1 (in use)"),
                 QStringLiteral("STLINK-V3 – /dev/ttyACM2"),
                 QStringLiteral("SiK Radio – /dev/ttyUSB0"),
                 QStringLiteral("/dev/ttyS0"),
             }));
    QCOMPARE(entries(&GPSSerialPortEntry::value).first(), QStringLiteral("/dev/ttyACM0"));

    // The mark follows the vehicle link at the next scan; the receiver's own claim never marks its port, even while
    // a disconnected session's worker still holds it.
    vehicleLink.reset();
    receiver.disconnectReceiver();
    serial.manager.rescan();
    QCOMPARE(entries(&GPSSerialPortEntry::label).at(1), QStringLiteral("CubeOrange+ – /dev/ttyACM1"));
    QVERIFY(serial.manager.isPortReserved(QStringLiteral("/dev/ttyACM0")));
    QCOMPARE(entries(&GPSSerialPortEntry::label).first(), QStringLiteral("u-blox GNSS receiver – /dev/ttyACM0 (USB 3-9.3)"));
    harness.workers.finishRetired();
    QVERIFY(!serial.manager.isPortReserved(QStringLiteral("/dev/ttyACM0")));

    // A receiver set up as a base there is listed by its model from then on, which tells receivers of one make apart.
    configuration.receiverRole = RTKSettings::ConfiguredBase;
    configuration.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::ublox);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    harness.workers.current()->ready(QStringLiteral("ZED-F9P HPG 1.51"), 115200);
    const QString model = QStringLiteral("ZED-F9P HPG 1.51 (last used here) – /dev/ttyACM0 (USB 3-9.3)");
    QCOMPARE(entries(&GPSSerialPortEntry::label).first(), model);
    receiver.disconnectReceiver();
    harness.workers.finishRetired();
    serial.manager.rescan();
    QCOMPARE(entries(&GPSSerialPortEntry::label).first(), model);
    QCOMPARE(entries(&GPSSerialPortEntry::label).at(1), QStringLiteral("CubeOrange+ – /dev/ttyACM1"));
}

void GPSReceiverTest::_serialPortEntryValue_data()
{
    QTest::addColumn<QString>("stableName");
    QTest::addColumn<bool>("twin");
    QTest::addColumn<QString>("saved");
    QTest::addColumn<QString>("value");
    const QString location = QStringLiteral("/test/usb/001/004");
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    QTest::newRow("no-stable-name") << QString() << false << QString() << location;
    QTest::newRow("stable-name") << stableName << false << QString() << stableName;
    // Receivers of a kind that have no serial number share a stable name, which then finds neither.
    QTest::newRow("shared-stable-name") << stableName << true << QString() << location;
    // An older build saved the system location, as does a choice made before the user let QGC open the device.
    QTest::newRow("saved-by-system-location") << stableName << false << location << location;
}

void GPSReceiverTest::_serialPortEntryValue()
{
    QFETCH(QString, stableName);
    QFETCH(bool, twin);
    QFETCH(QString, saved);
    QFETCH(QString, value);
    SerialPortManager::Port port = usbPort(QStringLiteral("/test/usb/001/004"), stableName);
    port.description = QStringLiteral("u-blox GNSS receiver");
    QList<SerialPortManager::Port> ports{port};
    if (twin) {
        ports.append(usbPort(QStringLiteral("/test/usb/001/005"), stableName));
    }
    TestSerialPorts serial(ports);
    GPSReceiver receiver(nullptr, nullptr, {.serialPorts = &serial.manager});
    serial.manager.rescan();
    // The entry follows the saved device without waiting for the next scan.
    receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, saved, 115200));

    // The picker stores the name that finds the port again, or the saved one for the port that it names, and shows the
    // device's name and system location whichever it stores.
    const GPSSerialPortEntry entry = receiver.serialPortEntries().value(0);
    QCOMPARE(entry.value, value);
    QCOMPARE(entry.label, QStringLiteral("u-blox GNSS receiver – /test/usb/001/004"));
}

void GPSReceiverTest::_stableNamedPortsInUse()
{
    // The receiver and a radio that a vehicle link has open, each saved by its stable name.
    const QString receiverName = QStringLiteral("usb:1546:01a9:R1");
    const QString radioName = QStringLiteral("usb:0403:6015:L1");
    SerialPortManager::Port receiverPort = usbPort(QStringLiteral("/test/usb/001/004"), receiverName);
    receiverPort.description = QStringLiteral("u-blox GNSS receiver");
    SerialPortManager::Port radioPort = usbPort(QStringLiteral("/test/usb/001/005"), radioName);
    radioPort.description = QStringLiteral("FT231X USB UART");
    TestSerialPorts serial({receiverPort, radioPort});
    ScriptedGPSReceiver harness(nullptr, {.serialPorts = &serial.manager});
    GPSReceiver& receiver = harness.receiver;
    auto configuration = serialConfiguration(kPassiveManufacturer, receiverName, 115200);
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    serial.manager.rescan();
    auto vehicleLink = serial.manager.reservePort(radioName);
    QVERIFY(vehicleLink);
    QVERIFY(receiver.connectReceiver());
    QVERIFY(serial.manager.isPortReserved(receiverPort.systemLocation));
    serial.manager.rescan();

    // The link's port is marked and the receiver's own is not, under the names the picker shows them by.
    QStringList labels;
    for (const GPSSerialPortEntry& entry : receiver.serialPortEntries()) {
        labels.append(entry.label);
    }
    QCOMPARE(labels, (QStringList{QStringLiteral("u-blox GNSS receiver – /test/usb/001/004"), QStringLiteral("FT231X USB UART – /test/usb/001/005 (in use)")}));
}

void GPSReceiverTest::_serialReservationSurvivesDelayedStop_data()
{
    QTest::addColumn<bool>("unplug");
    QTest::newRow("disconnect-passive") << false;
    QTest::newRow("unplug-base") << true;
}

void GPSReceiverTest::_serialReservationSurvivesDelayedStop()
{
    QFETCH(bool, unplug);
    const auto device = QStringLiteral("/test/selected");
    TestSerialPorts serial({rtkPort(device)});
    GPSReceiver receiver(nullptr, nullptr, {.serialPorts = &serial.manager});
    BlockedTransportGate gate;
    auto configuration = serialConfiguration(unplug ? gpsReceiverManufacturerForType(GPSType::ublox) : kPassiveManufacturer, device, 115200);
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    receiver._serial->setTransportFactory([factory = gate.factory()](const QString&, GPSCancelToken cancelToken) { return factory(std::move(cancelToken)); });
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(gate.entered(), TestTimeout::mediumMs());
    QPointer<GPSReceiverWorker> worker = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(worker);
    emit worker->receiverReady();
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::shortMs());
    bool heartbeat = false;
    QTimer::singleShot(0, &receiver, [&heartbeat] { heartbeat = true; });
    // The worker stays blocked until the gate opens, so a disconnect that waited for it would not return.
    if (unplug) {
        serial.plug({});
    } else {
        receiver.disconnectReceiver();
    }
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QTRY_VERIFY_WITH_TIMEOUT(heartbeat, TestTimeout::shortMs());
    QVERIFY(worker && worker->_thread && worker->_thread->isRunning());
    QVERIFY(serial.manager.isPortReserved(device));
    gate.release();
    QTRY_VERIFY_WITH_TIMEOUT(worker.isNull(), TestTimeout::mediumMs());
    QVERIFY(serial.manager.canReservePort(device));
}

void GPSReceiverTest::_passiveSerialBaud_data()
{
    QTest::addColumn<uint>("baud");
    QTest::newRow("auto-skips-unsupported") << 0U;
    QTest::newRow("minimum") << 1200U;
    QTest::newRow("maximum") << 4000000U;
}

void GPSReceiverTest::_passiveSerialBaud()
{
    QFETCH(uint, baud);
    const auto device = QStringLiteral("/test/passive");
    TestSerialPorts serial({serialPort(device)});
    auto state = std::make_shared<PassiveTransportState>();
    state->replyAt = baud ? 0U : 9600U;
    QStringList progress;
    GPSReceiver receiver(nullptr, nullptr, {.serialPorts = &serial.manager});
    const QString key = receiver._memory(true, {}, device).detectionKey();
    const auto cleanup = qScopeGuard([&key] { QSettings().remove(key); });
    connect(&receiver, &GPSReceiver::statusTextChanged, &receiver, [&] {
        if (receiver.statusText().contains(QStringLiteral("baud"))) {
            progress.append(receiver.statusText());
        }
    });
    auto configuration = serialConfiguration(kPassiveManufacturer, device, baud);
    configuration.autoConnect = false;
    receiver.setConfiguration(configuration);
    receiver._serial->setTransportFactory(passiveSerialFactory(state));
    const auto releaseWorker = qScopeGuard([&] { state->releaseRead.release(); });
    // The user's Connect claims the port through the application's serial ports.
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable() && state->reading.available() > 0, TestTimeout::mediumMs());
    receiver.tick();
    QCOMPARE(receiver.diagnostics().configurationMs, -1);
    QCOMPARE(receiver.diagnostics().detectionMs >= 0, !baud);
    QCOMPARE(receiver.diagnostics().messageAgeSeconds >= 0, !baud);
    if (baud) {
        QVERIFY(progress.isEmpty());
        QCOMPARE(state->baud.load(), baud);
        QCOMPARE(state->baudChanges.load(), 1U);
    } else {
        QCOMPARE(progress, QStringList{QStringLiteral("Listening at 9600 baud (2 of 9)")});
        QCOMPARE(state->baud.load(), state->replyAt);
        QCOMPARE(state->baudChanges.load(), 2U);
        QTRY_COMPARE_WITH_TIMEOUT(solution(*receiver.facts()).used, 8, TestTimeout::shortMs());
        QTRY_VERIFY_WITH_TIMEOUT(receiver.acceptedPositionObservation(GPSObservation::PositionUse::Gga), TestTimeout::shortMs());
        QVERIFY(!receiver.statusText().contains(QStringLiteral("baud")));
    }
    QCOMPARE(state->writes.load(), 0U);
    QVERIFY(!receiver.facts()->active()->rawValue().toBool());
    QVERIFY(!receiver.facts()->valid()->rawValue().toBool());
    QVERIFY(serial.manager.isPortReserved(device));
    state->releaseRead.release();
    receiver.disconnectReceiver();
    QVERIFY(!receiver.hasReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(serial.manager.canReservePort(device), TestTimeout::mediumMs());
    if (baud) {
        QVERIFY(!QSettings().contains(key));
        return;
    }
    progress.clear();
    state = std::make_shared<PassiveTransportState>();
    state->replyAt = 9600;
    receiver._serial->setTransportFactory(passiveSerialFactory(state));
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable() && state->reading.available() > 0, TestTimeout::mediumMs());
    QCOMPARE(progress, QStringList{QStringLiteral("Listening at 9600 baud (1 of 9)")});
    QCOMPARE(state->baudChanges.load(), 1U);
    QCOMPARE(state->writes.load(), 0U);
}

void GPSReceiverTest::_cancelPassiveScan()
{
    const QString first = QStringLiteral("/test/scanning");
    const QString second = QStringLiteral("/test/replacement");
    TestSerialPorts serial({serialPort(first), serialPort(second)});
    const auto state = std::make_shared<PassiveTransportState>();
    GPSReceiver receiver(nullptr, nullptr, {.serialPorts = &serial.manager});
    receiver._serial->setTransportFactory(passiveSerialFactory(state));
    const auto releaseWorker = qScopeGuard([&] { state->releaseRead.release(); });
    receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, first, 0));
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(state->reading.available() && receiver.statusText().contains(QStringLiteral("115200 baud")), TestTimeout::mediumMs());
    QVERIFY(!receiver.facts()->telemetryAvailable());
    auto* const worker = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(worker);
    // Leave progress queued across retirement and the start of another scan.
    emit worker->baudProbeStarted(9600, 2, 9, GPSType::passive);
    receiver.disconnectReceiver();
    QVERIFY(serial.manager.isPortReserved(first));

    ScriptedReceiverWorkerFactory replacement;
    receiver.setWorkerFactory(replacement.workerFactory());
    receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, second, 0));
    QVERIFY(receiver.connectReceiver());
    QSignalSpy changes(&receiver, &GPSReceiver::statusTextChanged);
    deliverQueuedCalls();
    QVERIFY(changes.isEmpty());
    QVERIFY(!receiver.statusText().contains(QStringLiteral("baud")));
    state->releaseRead.release();
    QTRY_VERIFY_WITH_TIMEOUT(serial.manager.canReservePort(first), TestTimeout::mediumMs());
    QCOMPARE(state->baudChanges.load(), 1U);
    QCOMPARE(state->writes.load(), 0U);
    QVERIFY(receiver.errorMessage().isEmpty());
    QVERIFY(serial.manager.isPortReserved(second));
    replacement.current()->ready();
    QVERIFY(receiver.facts()->telemetryAvailable());
}
#endif
