#include "GPSReceiverFactGroupTest.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <optional>

#include <QtTest/QSignalSpy>

#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "ManualScheduler.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"

using namespace GPSTest;

void GPSReceiverFactGroupTest::_defaultsWithoutReceiver()
{
    GPSReceiver receiver;
    QVERIFY(!receiver.facts()->telemetryAvailable());
    GPSReceiverFactGroup& facts = *receiver.facts();
    // The status without a receiver is what the Fact metadata declares as the default.
    for (const QString& name : facts.factNames()) {
        const Fact* fact = facts.getFact(name);
        const QVariant value = fact->rawValue();
        const QVariant expected = fact->rawDefaultValue();
        QVERIFY2(value == expected || (std::isnan(value.toDouble()) && std::isnan(expected.toDouble())), qPrintable(name));
    }
    // Unreported values are unavailable rather than zero.
    QVERIFY(std::isnan(facts.currentAccuracy()->rawValue().toDouble()));
    QCOMPARE(solution(facts), Solution{});
}

void GPSReceiverFactGroupTest::_surveyTargetsFollowSession()
{
    using namespace std::chrono_literals;
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    auto& facts = *receiver.facts();
    auto config = receiverConfiguration();
    config.base = surveyInBase(1.25, 90s);
    QVERIFY(connectOverTcp(receiver, config));

    // Settings edited while connecting apply to the next session.
    config = receiver.configuration();
    config.base = surveyInBase(3.5, 600s);
    receiver.setConfiguration(config);
    harness.workers.current()->ready();
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 90);
    QCOMPARE(facts.targetAccuracy()->rawValue().toDouble(), 1.25);
    harness.workers.current()->survey({.meanAccuracyMeters = 2.0, .duration = 270s, .active = true});
    QVERIFY(receiver.surveyOverdue());
    receiver.disconnectReceiver();
    QVERIFY(!receiver.surveyOverdue());
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 0);
    QVERIFY(std::isnan(facts.targetAccuracy()->rawValue().toDouble()));

    QVERIFY(receiver.connectReceiver());
    harness.workers.current()->ready();
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 600);
    QCOMPARE(facts.targetAccuracy()->rawValue().toDouble(), 3.5);
    receiver.disconnectReceiver();

    config.base = fixedBaseAt(47, 8, 500, 0.5f);
    QVERIFY(connectOverTcp(receiver, config));
    harness.workers.current()->ready();
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 0);
    QVERIFY(std::isnan(facts.targetAccuracy()->rawValue().toDouble()));
}

void GPSReceiverFactGroupTest::_surveyUpdatesTogether()
{
    using namespace std::chrono_literals;
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    auto& facts = *harness.receiver.facts();
    auto* worker = harness.workers.current();
    QSignalSpy target(facts.targetDuration(), &Fact::valueChanged);
    QSignalSpy satellites(facts.numSatellitesUsed(), &Fact::valueChanged);
    QSignalSpy duration(facts.currentDuration(), &Fact::valueChanged);
    worker->ready();
    QCOMPARE(target.size(), 1);
    worker->satellites({.inView = 12, .used = 9});
    connect(
        facts.currentDuration(), &Fact::valueChanged, this,
        [&] {
            QCOMPARE(facts.currentAccuracy()->rawValue().toDouble(), 1.25);
            QVERIFY(facts.active()->rawValue().toBool());
        },
        Qt::SingleShotConnection);
    const GPSSurveyReport report{.meanAccuracyMeters = 1.25, .duration = 60s, .active = true};
    worker->survey(report);
    worker->survey(report);
    QCOMPARE(duration.size(), 1);
    QVERIFY(satellites.isEmpty());
    QVERIFY(facts.numSatellitesUsed()->deferredValueChangeSignal());
    harness.receiver.disconnectReceiver();
    QCOMPARE(target.size(), 2);
    QCOMPARE(duration.size(), 2);
    QVERIFY(satellites.isEmpty());
}

void GPSReceiverFactGroupTest::_nestedSurveyReport_data()
{
    QTest::addColumn<bool>("fromPosition");
    QTest::newRow("position-changed") << true;
    QTest::newRow("duration-changed") << false;
}

void GPSReceiverFactGroupTest::_nestedSurveyReport()
{
    using namespace std::chrono_literals;
    QFETCH(bool, fromPosition);
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    auto& facts = *harness.receiver.facts();
    QObject observer;
    const auto restart = [&] {
        worker->survey({.meanAccuracyMeters = 6.0, .duration = 1s, .active = true});
        QVERIFY(facts.active()->rawValue().toBool());
    };
    if (fromPosition) {
        connect(&facts, &GPSReceiverFactGroup::currentBasePositionChanged, &observer, restart, Qt::SingleShotConnection);
    } else {
        connect(facts.currentDuration(), &Fact::rawValueChanged, &observer, restart, Qt::SingleShotConnection);
    }

    worker->survey({.position = kSurveyedPosition, .meanAccuracyMeters = 0.75, .duration = 210s, .valid = true});
    QVERIFY(facts.active()->rawValue().toBool());
    QVERIFY(!facts.valid()->rawValue().toBool());
    QCOMPARE(facts.currentDuration()->rawValue().toInt(), 1);
    QCOMPARE(facts.currentAccuracy()->rawValue().toDouble(), 6.0);
    QVERIFY(!facts.canSaveCurrentBasePosition());
    QVERIFY(!facts.surveyPosition().isValid());
}

void GPSReceiverFactGroupTest::_replaceDuringSurveyPublication()
{
    using namespace std::chrono_literals;
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    auto& facts = *receiver.facts();
    QObject observer;
    connect(
        facts.currentDuration(), &Fact::valueChanged, &observer,
        [&] {
            receiver.disconnectReceiver();
            auto config = receiverConfiguration();
            config.base = surveyInBase(1.25, 90s);
            QVERIFY(connectOverTcp(receiver, config));
            auto* replacement = harness.workers.current();
            replacement->ready();
            replacement->survey({.meanAccuracyMeters = 4.0, .duration = 7s, .active = true});
        },
        Qt::SingleShotConnection);

    worker->survey({.position = kSurveyedPosition, .meanAccuracyMeters = 0.75, .duration = 210s, .valid = true});
    QVERIFY(facts.telemetryAvailable());
    QCOMPARE(facts.targetDuration()->rawValue().toInt(), 90);
    QCOMPARE(facts.targetAccuracy()->rawValue().toDouble(), 1.25);
    QCOMPARE(facts.currentDuration()->rawValue().toInt(), 7);
    QCOMPARE(facts.currentAccuracy()->rawValue().toDouble(), 4.0);
    QVERIFY(facts.active()->rawValue().toBool());
    QVERIFY(!facts.valid()->rawValue().toBool());
    QVERIFY(!facts.surveyPosition().isValid());
    QVERIFY(!facts.canSaveCurrentBasePosition());
}

void GPSReceiverFactGroupTest::_satelliteCounts_data()
{
    // -1 is a count the report leaves out, which the Facts show as unavailable.
    QTest::addColumn<int>("inView");
    QTest::addColumn<int>("used");
    QTest::newRow("unavailable") << -1 << -1;
    QTest::newRow("count-only") << -1 << 7;
    QTest::newRow("unknown-usage") << 3 << -1;
    QTest::newRow("none") << 0 << 0;
}

void GPSReceiverFactGroupTest::_satelliteCounts()
{
    QFETCH(int, inView);
    QFETCH(int, used);
    GPSSatelliteReport report;
    report.timestampUs = 1;
    if (inView >= 0) {
        report.inView = inView;
    }
    if (used >= 0) {
        report.used = used;
    }
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    GPSReceiverFactGroup& facts = *harness.receiver.facts();
    harness.workers.current()->satellites(report);
    QCOMPARE(solution(facts), (Solution{.inView = inView, .used = used}));
    harness.receiver.disconnectReceiver();
    QCOMPARE(solution(facts), Solution{});
}

void GPSReceiverFactGroupTest::_currentBaseSaveValidity_data()
{
    QTest::addColumn<QString>("field");
    QTest::addColumn<double>("value");
    QTest::addColumn<QString>("problem");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    // Coordinate and wire limits are the base-station validator's; one row shows they apply.
    QTest::newRow("known-zero-accuracy") << "currentAccuracy" << 0.0 << QString();
    QTest::newRow("unavailable-accuracy") << "currentAccuracy" << nan << QStringLiteral("valid accuracy estimate");
    QTest::newRow("negative-accuracy") << "currentAccuracy" << -1.0 << QStringLiteral("valid accuracy estimate");
    QTest::newRow("float-accuracy-overflow") << "currentAccuracy" << 1e100 << QStringLiteral("outside the supported range");
    QTest::newRow("wire-altitude-overflow") << "currentAltitude" << 21474838.0 << QStringLiteral("outside the supported range");
}

void GPSReceiverFactGroupTest::_currentBaseSaveValidity()
{
    QFETCH(QString, field);
    QFETCH(double, value);
    QFETCH(QString, problem);
    const bool expected = problem.isEmpty();
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    ScriptedReceiverWorker* const worker = harness.workers.current();
    GPSReceiverFactGroup& facts = *harness.receiver.facts();
    GPSSurveyReport survey{.position = kSurveyedPosition, .meanAccuracyMeters = 1.0};
    worker->survey(survey);
    QVERIFY(!facts.canSaveCurrentBasePosition());
    survey.valid = true;
    worker->survey(survey);
    QVERIFY(facts.canSaveCurrentBasePosition());
    QCOMPARE(facts.currentBasePosition(), std::optional(GPSBaseStationConfig::Fixed{.position = survey.position, .accuracyMeters = 1.0f}));
    QSignalSpy changes(&facts, &GPSReceiverFactGroup::currentBasePositionChanged);
    if (field == QLatin1String("currentAccuracy")) {
        survey.meanAccuracyMeters = std::isnan(value) ? std::nullopt : std::optional(value);
    } else {
        survey.position.altitudeMeters = static_cast<float>(value);
    }
    worker->survey(survey);
    // Notified only when the result changes.
    QCOMPARE(changes.size(), expected ? 0 : 1);
    QCOMPARE(facts.canSaveCurrentBasePosition(), expected);
    QCOMPARE(facts.property("canSaveCurrentBasePosition").toBool(), expected);
    QVERIFY2(expected ? facts.surveySaveProblem().isEmpty() : facts.surveySaveProblem().contains(problem), qPrintable(facts.surveySaveProblem()));
    survey.valid = false;
    worker->survey(survey);
    QVERIFY(!facts.canSaveCurrentBasePosition());
    QVERIFY(facts.surveySaveProblem().isEmpty());
}

void GPSReceiverFactGroupTest::_integrityFacts()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    QVERIFY(connectOverTcp(receiver));
    ScriptedReceiverWorker* const worker = harness.workers.current();
    GPSReceiverFactGroup& facts = *receiver.facts();
    GPSPositionReport report = fixReport(GPSFixQuality::Fix3D);
    report.integrity.jamming.state = GPSIntegrityReport::JammingState::Warning;
    report.integrity.spoofing.state = GPSIntegrityReport::SpoofingState::Indicated;
    worker->position(report);
    QCOMPARE(solution(facts), (Solution{.fixType = GPSFixQuality::Fix3D, .jamming = 2, .spoofing = 2}));
    QCOMPARE(facts.jammingState()->enumStringValue(), QStringLiteral("Warning"));
    QVERIFY(facts.receiverWarning());
    report.integrity = {};
    worker->position(report);
    QCOMPARE(facts.jammingState()->rawValue().toInt(), 0);
    QVERIFY(!facts.receiverWarning());
    report.integrity.jamming.state = GPSIntegrityReport::JammingState::Ok;
    report.integrity.spoofing.state = GPSIntegrityReport::SpoofingState::None;
    report.integrity.antenna.state = GPSIntegrityReport::AntennaState::Ok;
    worker->position(report);
    QCOMPARE(facts.antennaState()->enumStringValue(), QStringLiteral("OK"));
    QVERIFY(!facts.receiverWarning());
    QSignalSpy warning(&facts, &GPSReceiverFactGroup::receiverWarningChanged);
    report.integrity.jamming.state = GPSIntegrityReport::JammingState::Critical;
    worker->position(report);
    QVERIFY(facts.receiverWarning());
    QCOMPARE(warning.size(), 1);
    // An open or shorted antenna warns on its own.
    for (const auto& [state, name] :
         {std::pair{GPSIntegrityReport::AntennaState::Open, QStringLiteral("Open")}, std::pair{GPSIntegrityReport::AntennaState::Short, QStringLiteral("Short")}}) {
        report.integrity.antenna.state = state;
        worker->position(report);
        report.integrity.jamming.state = GPSIntegrityReport::JammingState::Ok;
        worker->position(report);
        QCOMPARE(facts.antennaState()->enumStringValue(), name);
        QVERIFY(facts.receiverWarning());
    }
    QCOMPARE(warning.size(), 1);
    receiver.disconnectReceiver();
    QCOMPARE(solution(facts), Solution{});
    QVERIFY(!facts.receiverWarning());
}

void GPSReceiverFactGroupTest::_silentReceiverClearsSolution()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    QVERIFY(connectOverTcp(harness.receiver));
    ScriptedReceiverWorker* const worker = harness.workers.current();
    GPSReceiverFactGroup& facts = *harness.receiver.facts();
    GPSSatelliteReport satellites;
    satellites.inView = 12;
    satellites.used = 9;
    satellites.constellations = {{GPSConstellation::GPS, 12, 9}};
    satellites.satellites = {{GPSConstellation::GPS, 4, 90, 45, true, 35, GPSSatellite::Use::Used}};
    QSignalSpy countsChanged(&facts, &GPSReceiverFactGroup::constellationsChanged);
    QSignalSpy skyChanged(&facts, &GPSReceiverFactGroup::satellitesChanged);
    worker->satellites(satellites);
    ++satellites.timestampUs;
    worker->satellites(satellites);
    QCOMPARE(countsChanged.size(), 1);
    QCOMPARE(skyChanged.size(), 1);
    satellites.satellites.first().signalDbHz = 42;
    worker->satellites(satellites);
    QCOMPARE(facts.constellations(), satellites.constellations);
    QCOMPARE(facts.satellites(), satellites.satellites);
    QCOMPARE(countsChanged.size(), 1);
    QCOMPARE(skyChanged.size(), 2);
    auto report = fixReport(GPSFixQuality::Fix3D);
    report.integrity.jamming.state = GPSIntegrityReport::JammingState::Warning;
    report.integrity.antenna.state = GPSIntegrityReport::AntennaState::Open;
    worker->position(report);
    QCOMPARE(solution(facts),
             (Solution{.fixType = GPSFixQuality::Fix3D,
                       .inView = 12,
                       .used = 9,
                       .jamming = static_cast<int>(GPSIntegrityReport::JammingState::Warning),
                       .antenna = static_cast<int>(GPSIntegrityReport::AntennaState::Open)}));

    // Passive and position-only links stay connected while silent; their last solution must not linger.
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(6)));
    QCOMPARE(solution(facts), Solution{});
    QVERIFY(facts.satellites().isEmpty());
    QVERIFY(facts.constellations().isEmpty());
    QCOMPARE(countsChanged.size(), 2);
    QCOMPARE(skyChanged.size(), 3);
}

void GPSReceiverFactGroupTest::_summaryLabel()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    QSignalSpy changed(&receiver, &GPSReceiver::summaryLabelChanged);
    QVERIFY(receiver.summaryLabel().isEmpty());
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    harness.workers.current()->ready();
    harness.workers.current()->position(fixReport(GPSFixQuality::RTKFixed));
    QCOMPARE(receiver.summaryLabel(), GPSReceiver::tr("Fixed", "RTK fixed fix"));
    harness.workers.current()->position(fixReport(GPSFixQuality::NoFix));
    QCOMPARE(receiver.property("summaryLabel").toString(), GPSReceiver::tr("No fix"));
    QCOMPARE(changed.size(), 2);
    receiver.disconnectReceiver();
    QVERIFY(receiver.summaryLabel().isEmpty());

    // A configured base reports its survey state instead of its fix.
    QVERIFY(connectOverTcp(receiver));
    QCOMPARE(receiver.activeRole(), RTKSettings::ConfiguredBase);
    const QString waiting = GPSReceiver::tr("Waiting", "Base corrections withheld until the position is valid");
    auto* const worker = harness.workers.current();
    worker->ready();
    QCOMPARE(receiver.summaryLabel(), waiting);
    worker->survey({.active = true});
    QCOMPARE(receiver.summaryLabel(), GPSReceiver::tr("Survey", "Base survey-in in progress"));
    worker->survey({.valid = true});
    QCOMPARE(receiver.summaryLabel(), GPSReceiver::tr("Base"));
    worker->survey({});
    QCOMPARE(receiver.summaryLabel(), waiting);
    QCOMPARE(changed.size(), 7);
    receiver.disconnectReceiver();
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(gpsReceiverManufacturerForType(GPSType::septentrio))));
    harness.workers.current()->ready();
    QCOMPARE(receiver.summaryLabel(), GPSReceiver::tr("Base"));
}

UT_REGISTER_TEST(GPSReceiverFactGroupTest, TestLabel::Unit)
