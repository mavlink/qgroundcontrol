#include "GPSSolutionHistoryTest.h"

#include <chrono>
#include <limits>
#include <utility>

#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Corrections/Support/CorrectionFixture.h"
#include "GPSCorrectionManager.h"
#include "GPSSolutionHistory.h"
#include "ManualScheduler.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"

using namespace GPSTest;
using namespace std::chrono_literals;

namespace {

using Metric = GPSSolutionHistory::Metric;

GPSSolutionReading satellites(double used, GPSFixQuality fixType = GPSFixQuality::Fix3D)
{
    GPSSolutionReading reading;
    reading.fixType = fixType;
    reading.satellitesUsed = used;
    return reading;
}

}  // namespace

void GPSSolutionHistoryTest::_keepsRecentReadings()
{
    ManualScheduler scheduler;
    GPSSolutionHistory history(&scheduler, nullptr);
    QSignalSpy emptied(&history, &GPSSolutionHistory::emptyChanged);
    QVERIFY(qIsNaN(history.maximum(Metric::SatellitesUsed, 60)));

    history.add(satellites(5));
    // A receiver that reports ten times a second does not fill the history faster.
    QVERIFY(scheduler.advanceBy(100ms));
    history.add(satellites(50));
    QVERIFY(scheduler.advanceBy(900ms));
    history.add(satellites(7));
    QCOMPARE(history.minimum(Metric::SatellitesUsed, 60), 5.);
    QCOMPARE(history.maximum(Metric::SatellitesUsed, 60), 7.);
    QCOMPARE(history.at(0).satellitesUsed, 7.);
    QCOMPARE(history.at(1).satellitesUsed, 5.);
    QVERIFY(qIsNaN(history.at(30).satellitesUsed));

    // Old readings leave the chosen range, and then the history.
    QVERIFY(scheduler.advanceBy(60s));
    QVERIFY(qIsNaN(history.maximum(Metric::SatellitesUsed, 30)));
    QVERIFY(scheduler.advanceBy(GPSSolutionHistory::SPAN));
    history.add(satellites(9));
    QCOMPARE(history.minimum(Metric::SatellitesUsed, 2 * history.spanSeconds()), 9.);

    QCOMPARE(emptied.size(), 1);
    history.clear();
    QVERIFY(history.empty());
    QCOMPARE(emptied.size(), 2);
}

void GPSSolutionHistoryTest::_breaksLinesAtGaps()
{
    ManualScheduler scheduler;
    GPSSolutionHistory history(&scheduler, nullptr);
    history.add(satellites(0));
    QVERIFY(scheduler.advanceBy(2s));
    history.add(satellites(10));
    QVERIFY(scheduler.advanceBy(1s));
    // Unknown, and then silent.
    history.add(GPSSolutionReading{});
    QVERIFY(scheduler.advanceBy(1s));
    history.add(satellites(5));
    QVERIFY(scheduler.advanceBy(6s));
    history.add(satellites(5));

    const QList<QPolygonF> expected{{{0, 100}, {40, 0}}, {{80, 50}}, {{200, 50}}};
    QCOMPARE(history.lines(Metric::SatellitesUsed, 10, 200, 100, 0, 10), expected);
    QVERIFY(history.lines(Metric::SatellitesUsed, 10, 200, 100, 0, 0).isEmpty());
    QVERIFY(history.lines(Metric::SignalStrength, 10, 200, 100, 0, 10).isEmpty());
}

void GPSSolutionHistoryTest::_scalesAccuracyLogarithmically()
{
    ManualScheduler scheduler;
    GPSSolutionHistory history(&scheduler, nullptr);
    GPSSolutionReading reading;
    reading.accuracyMeters = 0.1;
    history.add(reading);
    const auto lines = history.lines(Metric::Accuracy, 10, 100, 100, 0.01, 1);
    QCOMPARE(lines.size(), 1);
    QCOMPARE(lines.first().first(), QPointF(100, 50));
}

void GPSSolutionHistoryTest::_listsFixPeriods()
{
    ManualScheduler scheduler;
    GPSSolutionHistory history(&scheduler, nullptr);
    for (const GPSFixQuality fix : {GPSFixQuality::NoFix, GPSFixQuality::RTKFixed, GPSFixQuality::RTKFixed}) {
        history.add(satellites(5, fix));
        QVERIFY(scheduler.advanceBy(1s));
    }
    QVERIFY(scheduler.advanceBy(6s));
    history.add(satellites(5, GPSFixQuality::RTKFixed));

    // The same fix after a silence is a new period.
    const QList<GPSFixPeriod> expected{
        {.fixType = static_cast<int>(GPSFixQuality::NoFix), .startedAgo = 9, .endedAgo = 8},
        {.fixType = static_cast<int>(GPSFixQuality::RTKFixed), .startedAgo = 8, .endedAgo = 7},
        {.fixType = static_cast<int>(GPSFixQuality::RTKFixed), .startedAgo = 0, .endedAgo = 0}};
    QCOMPARE(history.fixPeriods(60), expected);
}

void GPSSolutionHistoryTest::_recordsReceiverReports()
{
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    const auto stopCorrections = qScopeGuard([&corrections]() { corrections.shutdown(); });
    ScriptedGPSReceiver scripted(&scheduler, {.corrections = &corrections});
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    scripted.receiver.setConfiguration(configuration);
    QVERIFY(scripted.receiver.connectReceiver());
    ScriptedReceiverWorker* const worker = scripted.workers.current();
    worker->ready();
    const GPSSolutionHistory* const history = scripted.receiver.solutionHistory();
    QVERIFY(history->empty());

    // Only the satellites used count, and only those with a known signal.
    GPSSatelliteReport satelliteReport;
    satelliteReport.used = 3;
    satelliteReport.satellites = {
        {.constellation = GPSConstellation::GPS, .id = 1, .signalDbHz = 40, .use = GPSSatellite::Use::Used},
        {.constellation = GPSConstellation::GPS, .id = 2, .signalDbHz = 30, .use = GPSSatellite::Use::Used},
        {.constellation = GPSConstellation::GPS, .id = 3, .use = GPSSatellite::Use::Used},
        {.constellation = GPSConstellation::GPS, .id = 4, .signalDbHz = 10, .use = GPSSatellite::Use::Unused}};
    worker->satellites(satelliteReport);
    auto report = fixReport(GPSFixQuality::RTKFloat, 47.4, 8.5);
    report.navigation.horizontalAccuracyMeters = 0.25F;
    worker->position(report);

    const GPSSolutionReading reading = history->at(0);
    QCOMPARE(reading.fixType, GPSFixQuality::RTKFloat);
    QCOMPARE(reading.accuracyMeters, 0.25);
    QCOMPARE(reading.satellitesUsed, 3.);
    QCOMPARE(reading.signalDbHz, 35.);
    // No correction source is on, which is not a rate of zero.
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Inactive);
    QVERIFY(qIsNaN(reading.correctionBytesPerSecond));

    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster/MOUNT"));
    QVERIFY(scheduler.advanceBy(1s));
    // A held position's accuracy is the one it was given.
    report.navigation.fixType = GPSFixQuality::Static;
    worker->position(report);
    QCOMPARE(history->at(0).fixType, GPSFixQuality::Static);
    QVERIFY(qIsNaN(history->at(0).accuracyMeters));
    QCOMPARE(history->at(0).correctionBytesPerSecond, 0.);

    // Receivers that send only NMEA can leave out the accuracy and stop counting satellites at 12.
    satelliteReport.used = 31;
    worker->satellites(satelliteReport);
    report = fixReport(GPSFixQuality::RTKFloat, 47.4, 8.5);
    report.navigation.horizontalAccuracyMeters = std::numeric_limits<float>::quiet_NaN();
    report.navigation.horizontalDop = 0.6F;
    for (const auto& [reported, expected] : {std::pair(12, 31.), std::pair(5, 5.)}) {
        QVERIFY(scheduler.advanceBy(1s));
        report.navigation.satellitesUsed = static_cast<uint8_t>(reported);
        worker->position(report);
        QVERIFY(qIsNaN(history->at(0).accuracyMeters));
        QCOMPARE(history->at(0).satellitesUsed, expected);
    }
}

void GPSSolutionHistoryTest::_separatesReceivers()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver scripted(&scheduler);
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    useTcp(configuration);
    scripted.receiver.setConfiguration(configuration);
    const GPSSolutionHistory* const history = scripted.receiver.solutionHistory();
    const auto connectAndReport = [&scripted]() {
        QVERIFY(scripted.receiver.connectReceiver());
        scripted.workers.current()->ready();
        scripted.workers.current()->position(fixReport(GPSFixQuality::Fix3D, 47.4, 8.5));
    };
    QVERIFY_NO_FAILURE(connectAndReport());
    QVERIFY(!history->empty());

    // The history shows the outage of a receiver that comes back, but does not mix two receivers.
    scripted.receiver.disconnectReceiver();
    QVERIFY(scheduler.advanceBy(10s));
    QVERIFY_NO_FAILURE(connectAndReport());
    QCOMPARE(history->fixPeriods(60).size(), 2);
    scripted.receiver.disconnectReceiver();
    configuration.tcpHost = QStringLiteral("other.test");
    scripted.receiver.setConfiguration(configuration);
    QVERIFY(scheduler.advanceBy(10s));
    QVERIFY_NO_FAILURE(connectAndReport());
    QCOMPARE(history->fixPeriods(60).size(), 1);
}

UT_REGISTER_TEST(GPSSolutionHistoryTest)
