#include "GPSDriverTest.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <QtCore/QByteArray>

#include "GPSCancellation.h"
#include "GPSCommandChannel.h"
#include "GPSDecodedData.h"
#include "GPSDriver.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverFamilies.h"
#include "NMEASatellites.h"
#include "Protocols/Scenarios/GoldenScenarios.h"
#include "Protocols/Support/AshtechReceiverModel.h"
#include "Protocols/Support/FemtoReceiverModel.h"
#include "Protocols/Support/GPSBaseStationConfigs.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "Protocols/Support/QuectelReceiverModel.h"
#include "Protocols/Support/ReceiverBench.h"
#include "Protocols/Support/SBFReceiverModel.h"
#include "Protocols/Support/ScriptedReceiver.h"
#include "Protocols/Support/UBXReceiverModel.h"
#include "UBX/UBXMessageSchema.h"
#include "UBX/UBXPlan.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

const GPSCancelToken neverStop{};

/// What the receiver outputs next, replacing output the driver has not read.
void send(ScriptedReceiver& link, const QByteArray& bytes)
{
    link.clearReplies();
    link.queueReply(bytes);
}

/// Collects the result of every command into @a commands, which must outlive the driver.
GPSDriverObserver recordCommands(std::vector<GPSConfigurationEvidence>& commands)
{
    GPSDriverObserver observer;
    observer.commandFinished = [&commands](const GPSConfigurationEvidence& result) { commands.push_back(result); };
    return observer;
}

struct SatelliteStream
{
    GPSTestClock clock{GPSTestClock::START_US};
    ModelReceiver<ScriptedReceiver::Model> link{clock};
    GPSSatelliteReport latest;
    int satelliteReports = 0;
    int positions = 0;
    GPSDriver driver{GPSType::passive, link, {.baudRate = 115200}, _sinks(), clock.source()};

    void epoch(const QByteArray& bytes)
    {
        send(link, bytes);
        for (qsizetype offset = 0; offset < bytes.size() && link.hasQueuedReadData(); offset += GPSCommandChannel::READ_CHUNK_SIZE) {
            QCOMPARE(driver.receiveOutcome(20ms).error, GPSProtocolError::None);
        }
        QVERIFY(!link.hasQueuedReadData());
        clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
        QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::None);
    }

private:
    GPSDriverSinks _sinks()
    {
        GPSDriverSinks result;
        result.onSatelliteInfo = [this](const GPSSatelliteReport& report) {
            latest = report;
            ++satelliteReports;
        };
        result.onPosition = [this](const GPSPositionReport&) { ++positions; };
        return result;
    }
};

class ConfigurationProbeTransport
{
public:
    ConfigurationProbeTransport()
        : transport(neverStop)
    {
        transport.setClock(&clock);
        transport.setConfigurationWriteTimeoutHandler([this] { return cap; });
        transport.setWriteHandler([this](const QByteArray& bytes, const ScriptedReceiver::WriteContext& context) -> std::optional<GPSWriteResult> {
            ++boundedCalls;
            budgetMs = context.transportDeadline.remainingTime();
            if (delayReturn) {
                // A write that returns only after its deadline has passed.
                clock.advanceBy(static_cast<uint64_t>(budgetMs + 1) * 1000);
                const int length = bytes.size();
                return GPSWriteResult{GPSWriteStatus::Completed, length, length};
            }
            return GPSWriteResult{GPSWriteStatus::Unsupported};
        });
    }

    operator GPSTransport&() { return transport; }

    GPSTestClock clock{GPSTestClock::START_US};
    ScriptedReceiver transport;
    std::chrono::milliseconds cap{500};
    bool delayReturn = false;
    int boundedCalls = 0;
    qint64 budgetMs = 0;
};

}  // namespace

void GPSDriverTest::_ashtechSatelliteSnapshots()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<AshtechReceiverModel> link(clock);
    std::vector<GPSSatelliteReport> snapshots;
    GPSDriverSinks sinks;
    sinks.onSatelliteInfo = [&](const auto& snapshot) { snapshots.push_back(snapshot); };
    GPSDriver driver(GPSType::trimble, link, {.base = fixedBaseAt(47, 8, 500)}, sinks, clock.source());
    QVERIFY(driver.configure());
    unsigned epoch = 120000;
    const auto feed = [&](QByteArrayView body) {
        snapshots.clear();
        send(link, nmeaBytes(body) + nmeaBytes("GNRMC," + QByteArray::number(++epoch) + ".00,V,,,,,,,090926,,,N"));
        return driver.receiveOutcome(20ms);
    };
    QCOMPARE(feed("GPGSV,1,1,01,01,10,20,30").liveness, GPSReceiveLiveness::Data);
    QCOMPARE(snapshots.size(), size_t(1));
    QCOMPARE(snapshots[0].inView, std::optional<int>{1});
    QCOMPARE(feed("GLGSV,1,1,01,65,20,30,40").updates, GPSReceiveUpdates(GPSReceiveUpdate::Satellites));
    QCOMPARE(snapshots.back().inView, std::optional<int>{2});
    QCOMPARE(feed("GPGSV,1,1,02,01,10,20,30,33,15,25,35").liveness, GPSReceiveLiveness::Data);
    QCOMPARE(snapshots.back().inView, std::optional<int>{3});
    QCOMPARE(snapshots.back().constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 1, {}}, {GPSConstellation::GLONASS, 1, {}}, {GPSConstellation::SBAS, 1, {}}}));
    QCOMPARE(snapshots.back().satellites.size(), 3);
    QCOMPARE(snapshots.back().satellites.last().id, 120);
    QCOMPARE(snapshots.back().satellites.last().use, GPSSatellite::Use::Unknown);
    QCOMPARE(feed("GLGSV,1,1,00").liveness, GPSReceiveLiveness::Data);
    QCOMPARE(snapshots.back().inView, std::optional<int>{2});
    QCOMPARE(feed("GPGSV,1,1,00").liveness, GPSReceiveLiveness::Data);
    QCOMPARE(snapshots.size(), size_t(1));
    QCOMPARE(snapshots[0].inView, std::optional<int>{0});
    QVERIFY(snapshots[0].constellations.isEmpty());
    QVERIFY(snapshots[0].satellites.isEmpty());
}

void GPSDriverTest::_nativeIntegrityProvenance()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, UBXReceiverModel::Receiver::F9P);
    auto& receiver = transport.model;
    std::vector<GPSPositionReport> positions;
    GPSDriverSinks sinks;
    sinks.onPosition = [&](const auto& report) { positions.push_back(report); };
    GPSDriver driver(GPSType::ublox, transport, {.base = fixedBaseAt(47, 8, 500, 1)}, sinks, clock.source());
    QVERIFY(driver.configure());
    receiver.coalesceReplies = true;
    const auto navigation = [&](uint32_t tow) {
        auto pvt = ubxFix3D();
        (void) LittleEndian::write<int32_t>(pvt, 32, 500000);
        (void) LittleEndian::write<int32_t>(pvt, 36, 500000);
        receiver.queueBytes(ubxNavigationEpoch(pvt, tow));
        for (int attempt = 0; attempt < 12; ++attempt) {
            QVERIFY(!driver.receiveOutcome(20ms).terminal());
            if (!positions.empty()) {
                break;
            }
        }
    };
    QByteArray rf(28, '\0');
    rf[1] = 1;
    rf[5] = 3;
    receiver.queueFrame(0x0a, 0x38, rf);
    navigation(1000);
    QVERIFY(!positions.empty());
    const auto first = positions.back();
    QCOMPARE(first.integrity.jamming.state, GPSIntegrityReport::JammingState::Critical);
    QVERIFY(first.integrity.jamming.timestampUs > 0);

    // The next epoch, a second later, adds a spoofing indication.
    clock.advanceBy(1000000);
    QByteArray status(16, '\0');
    status[7] = 2 << 3;
    receiver.queueFrame(0x01, 0x03, status);
    navigation(2000);
    QCOMPARE(positions.size(), size_t{2});
    const auto second = positions.back();
    QCOMPARE(second.integrity.jamming.timestampUs, first.integrity.jamming.timestampUs);
    QVERIFY(second.integrity.spoofing.timestampUs > first.integrity.jamming.timestampUs);
    QCOMPARE(second.integrity.spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    const auto fresh = second.integrity.freshAt(first.integrity.jamming.timestampUs + 5'000'000);
    QCOMPARE(fresh.jamming.state, GPSIntegrityReport::JammingState::Unknown);
    QCOMPARE(fresh.spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(first.integrity.jamming.state, GPSIntegrityReport::JammingState::Critical);
}

void GPSDriverTest::_femtoSatelliteUsage()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<FemtoReceiverModel> link(clock);
    std::vector<GPSSatelliteReport> reports;
    GPSDriverSinks sinks;
    sinks.onSatelliteInfo = [&](const auto& report) { reports.push_back(report); };
    GPSDriver driver(GPSType::femto, link, {.base = fixedBaseAt(47, 8, 500)}, sinks, clock.source());
    QVERIFY(driver.configure());
    for (const auto& count : {QByteArray("12"), QByteArray("00"), QByteArray()}) {
        send(link, nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1," + count + ",0.9,545.4,M,46.9,M,,"));
        const auto result = driver.receiveOutcome(20ms);
        QCOMPARE(result.liveness, GPSReceiveLiveness::Data);
        QVERIFY(result.updates.testFlag(GPSReceiveUpdate::Satellites));
    }
    QCOMPARE(reports.size(), size_t(3));
    QVERIFY(!reports[0].inView);
    QCOMPARE(reports[0].used, std::optional<int>{12});
    QCOMPARE(reports[1].used, std::optional<int>{0});
    QVERIFY(!reports[2].used);
    QCOMPARE(reports[0].timestampUs, uint64_t{0});
}

void GPSDriverTest::_receiveOutcomes()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<FemtoReceiverModel> link(clock);
    GPSDriver driver(GPSType::femto, link, {.base = fixedBaseAt(47, 8, 500)}, {}, clock.source());
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);
    QVERIFY(driver.configure());
    QVERIFY(driver.configurationError().isEmpty());
    std::optional<GPSReadResult> readFailure;
    link.setReadHandler([&readFailure](uint8_t*, int, std::chrono::milliseconds) { return readFailure; });
    link.clearReplies();
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Idle);
    send(link, nmeaBytes("GPTXT,01,01,02,diagnostic"));
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Activity);
    const QString detail = QStringLiteral("Receiver disconnected: Gerät");
    readFailure = GPSReadResult{GPSReadStatus::Error, 0, detail};
    expectLogMessage(
        "GPS.Protocols.Femto", QtWarningMsg,
        QRegularExpression(QStringLiteral("Receiver read failed \\(status %1\\): %2").arg(static_cast<int>(GPSReadStatus::Error)).arg(QRegularExpression::escape(detail))));
    const auto failed = driver.receiveOutcome(0ms);
    verifyExpectedLogMessage();
    QCOMPARE(failed.error, GPSProtocolError::Transport);
    QCOMPARE(failed.detail, detail);
    QVERIFY(!link.fatalError());
    const auto latched = driver.receiveOutcome(0ms);
    QCOMPARE(latched.error, GPSProtocolError::Transport);
    QCOMPARE(latched.detail, detail);
    readFailure.reset();
    QVERIFY(driver.configure());
    QVERIFY(driver.configurationError().isEmpty());
    readFailure = GPSReadResult{GPSReadStatus::Cancelled, 0, QStringLiteral("Receiver stopped")};
    const auto cancelled = driver.receiveOutcome(0ms);
    QCOMPARE(cancelled.error, GPSProtocolError::Cancelled);
    QCOMPARE(cancelled.detail, readFailure->detail);
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Driver configuration failed"));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(driver.configurationError(), readFailure->detail);
    readFailure.reset();
    QVERIFY(driver.configure());
    QVERIFY(driver.configurationError().isEmpty());
    QVERIFY(driver.receiveOutcome(0ms).detail.isEmpty());
    // A link that failed between reads reports why, through a zero-length read.
    const QString linkDetail = QStringLiteral("Serial GPS input buffer exhausted");
    link.setReadHandler([&](uint8_t*, int length, std::chrono::milliseconds) {
        return length == 0 ? std::optional(GPSReadResult{GPSReadStatus::Overflow, 0, linkDetail}) : std::nullopt;
    });
    link.setFatalError(true);
    const auto lost = driver.receiveOutcome(0ms);
    QCOMPARE(lost.error, GPSProtocolError::Transport);
    QCOMPARE(lost.detail, linkDetail);
}

void GPSDriverTest::_correctionsFollowBaseValidity_data()
{
    namespace G = GPSTest::GoldenScenario;
    QTest::addColumn<GPSType>("type");
    QTest::addColumn<G::BenchFactory>("factory");
    QTest::addColumn<GPSReceiverConfig>("config");
    QTest::addColumn<Golden::StreamStep>("surveying");
    QTest::addColumn<Golden::StreamStep>("complete");

    const auto ublox = G::ubxStream();
    QTest::newRow("ublox-fragmented") << GPSType::ublox << G::ubxWire() << G::surveyIn(2, 180) << ublox[0] << ublox[1];
    const auto coalesced = G::ubxWire([](G::UBXBench& b) { b.model.readChunk = GPSCommandChannel::READ_CHUNK_SIZE; });
    QTest::newRow("ublox-coalesced") << GPSType::ublox << coalesced << G::surveyIn(2, 180) << ublox[0] << ublox[1];
    const auto trimble = G::ashtechStream();
    QTest::newRow("trimble") << GPSType::trimble << G::ashtech() << G::surveyIn(1, 100) << trimble[0] << trimble[1];
    const auto femto = G::femtoStream();
    QTest::newRow("femto") << GPSType::femto << G::femto() << G::surveyIn(1, 60) << femto[0] << femto[1];
    QTest::newRow("unicore") << GPSType::unicore << G::unicore() << G::averaging(5) << Golden::StreamStep{{}, 1s} << Golden::StreamStep{{}, 7s};
    const auto quectel = G::quectel([](G::QuectelBench& bench) {
        bench.model.role = 2;
        bench.model.base = "1,10,15.0,0.0000,0.0000,0.0000,0.0";
    });
    QTest::newRow("quectel") << GPSType::quectel << quectel << G::surveyIn(15, 10) << Golden::StreamStep{{}, 2s} << Golden::StreamStep{{}, 10s};
}

void GPSDriverTest::_correctionsFollowBaseValidity()
{
    QFETCH(GPSType, type);
    QFETCH(GoldenScenario::BenchFactory, factory);
    QFETCH(GPSReceiverConfig, config);
    QFETCH(Golden::StreamStep, surveying);
    QFETCH(Golden::StreamStep, complete);
    GPSTestClock clock(GPSTestClock::START_US);
    const auto bench = factory(clock);
    bench->startSession();
    GPSClock source = clock.source();
    if (bench->wait) {
        source.wait = bench->wait;
    }
    GPSSurveyReport status;
    QList<QByteArray> forwarded;
    GPSDriverSinks sinks;
    sinks.onSurveyIn = [&](const auto& report) { status = report; };
    sinks.onRTCM = [&](const auto& frame) { forwarded.append(frame.bytes); };
    GPSDriver driver(type, *bench, config, sinks, source);
    QVERIFY2(driver.configure(), qPrintable(driver.configurationError()));
    const auto receive = [&](const Golden::StreamStep& step) {
        if (!step.bytes.isEmpty()) {
            bench->queueReply(step.bytes);
        }
        const auto deadline = GPSDeadline::after(clock.nowUs(), step.duration);
        for (int i = 0; i < Golden::MAX_RECEIVE_CALLS; ++i) {
            QVERIFY(!driver.receiveOutcome(100ms).terminal());
            if (!bench->hasQueuedReadData() && clock.nowUs() >= deadline.untilUs) {
                return;
            }
        }
        QFAIL("Receiver did not finish the scripted step");
    };

    receive(surveying);
    QVERIFY(status.active && !status.valid);
    receive({GoldenScenario::rtcm1077()});
    QVERIFY(forwarded.isEmpty());
    receive(complete);
    QVERIFY(status.valid && !status.active);
    receive({GoldenScenario::rtcm1005()});
    QCOMPARE(forwarded, QList<QByteArray>{GoldenScenario::rtcm1005()});
    if (type == GPSType::ublox) {
        // Only the middle frame is withheld, even when all five events share one decoder batch.
        const auto revoked = GoldenScenario::navSvin(3000, {.duration = 1s, .valid = true, .active = true});
        const auto restored = GoldenScenario::navSvin(4000, {.duration = 181s, .valid = true});
        const auto burst = GoldenScenario::rtcm1077() + revoked + GoldenScenario::rtcm1005() + restored + GoldenScenario::rtcm1077();
        QVERIFY(burst.size() <= static_cast<qsizetype>(GPSCommandChannel::READ_CHUNK_SIZE));
        forwarded.clear();
        receive({burst});
        QCOMPARE(forwarded, (QList<QByteArray>{GoldenScenario::rtcm1077(), GoldenScenario::rtcm1077()}));
        QVERIFY(status.valid && !status.active);
        receive({GoldenScenario::navSvin(5000, {.duration = 1s, .valid = true, .active = true}) + GoldenScenario::rtcm1077()});
        QVERIFY(status.active && !status.valid);
        QCOMPARE(forwarded.size(), 2);
        bench->queueReply(GoldenScenario::rtcm1077());
        QCOMPARE(driver.receiveOutcome(100ms).liveness, GPSReceiveLiveness::Activity);
    }
}

void GPSDriverTest::_passiveCorrectionsWithoutBase()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    QByteArray forwarded;
    GPSDriverSinks sinks;
    sinks.onRTCM = [&](const auto& frame) { forwarded = frame.bytes; };
    GPSDriver driver(GPSType::passive, link, GoldenScenario::passiveInput(115200), sinks, clock.source());
    QVERIFY(driver.configure());
    send(link, GoldenScenario::rtcm1005());
    QCOMPARE(driver.receiveOutcome(100ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(forwarded, GoldenScenario::rtcm1005());
}

void GPSDriverTest::_passiveFirstReports()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ScriptedReceiver link(neverStop);
    link.setClock(&clock);
    const auto correction = GoldenScenario::rtcm1005();
    const auto position = nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
    send(link, correction + position);
    QList<GPSPositionReport> fixes;
    QList<GPSSatelliteReport> counts;
    QList<QByteArray> frames;
    GPSDriverSinks sinks;
    sinks.onPosition = [&](const auto& fix) { fixes.append(fix); };
    sinks.onSatelliteInfo = [&](const auto& report) { counts.append(report); };
    sinks.onRTCM = [&](const auto& frame) { frames.append(frame.bytes); };
    int decoded = 0;
    GPSDriverObserver observer;
    observer.decoded = [&](const auto&) { ++decoded; };
    GPSDriver driver(GPSType::passive, link, {}, std::move(sinks), clock.source(), std::move(observer));
    QVERIFY(driver.configure());
    const int duringScan = decoded;
    QVERIFY(duringScan > 0);
    QVERIFY(fixes.isEmpty() && counts.isEmpty() && frames.isEmpty());
    // A single read identified the rate. The receiver may send nothing else.
    const auto reads = link.reads();
    const auto initial = driver.receiveOutcome(1s);
    QCOMPARE(initial.liveness, GPSReceiveLiveness::Data);
    QVERIFY(initial.updates.testFlag(GPSReceiveUpdate::Position));
    QVERIFY(initial.updates.testFlag(GPSReceiveUpdate::Satellites));
    QCOMPARE(decoded, duringScan);
    QCOMPARE(link.reads(), reads);
    QCOMPARE(fixes.size(), 1);
    QCOMPARE(fixes.first().navigation.fixType, GPSFixQuality::Fix3D);
    QCOMPARE(counts.size(), 1);
    QCOMPARE(counts.first().used, std::optional<int>{8});
    QCOMPARE(frames, QList<QByteArray>{correction});
    QCOMPARE(driver.receiveOutcome(1ms).liveness, GPSReceiveLiveness::Idle);
    QCOMPARE(fixes.size(), 1);
    QCOMPARE(counts.size(), 1);
    QCOMPARE(frames.size(), 1);
    QCOMPARE(link.writes(), 0);
}

void GPSDriverTest::_passiveSwitchClearsSatellites()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    QList<GPSSatelliteReport> counts;
    GPSDriverSinks sinks;
    sinks.onSatelliteInfo = [&](const auto& report) { counts.append(report); };
    GPSDriver driver(GPSType::passive, link, {.baudRate = 115200}, std::move(sinks), clock.source());
    QVERIFY(driver.configure());
    const auto gga = nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
    send(link, gga);
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(counts.size(), 1);
    QCOMPARE(counts.first().used, std::optional<int>{8});

    // NAV-PVT takes over before the NMEA counts expire. It sends no NAV-SAT view.
    clock.advanceBy(std::chrono::microseconds(Passive::SOURCE_TIMEOUT).count());
    send(link, toByteArray(ubxNavigationEpoch(ubxFix3D(), 1000)));
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(counts.size(), 2);
    QVERIFY(!counts.last().used && !counts.last().inView);
    QCOMPARE(driver.receiveOutcome(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).liveness, GPSReceiveLiveness::Idle);
    QCOMPARE(counts.size(), 2);
}

void GPSDriverTest::_passiveSwitchClearsIntegrity()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    QList<GPSIntegrityReport> reports;
    GPSDriverSinks sinks;
    sinks.onPosition = [&](const auto& fix) { reports.append(fix.integrity); };
    GPSDriver driver(GPSType::passive, link, {.baudRate = 115200}, std::move(sinks), clock.source());
    QVERIFY(driver.configure());

    QByteArray rf(UBX::WIRE_SIZE<UBX::MonRf>, '\0');
    rf[1] = 1;
    rf[5] = 3;
    rf[6] = 4;
    QByteArray status(UBX::WIRE_SIZE<UBX::NavStatus>, '\0');
    status[7] = 2 << 3;
    expectLogMessage("GPS.Protocols.UBX", QtWarningMsg, QRegularExpression(QStringLiteral("txbuf alloc")));
    send(link, ubxBytes(UBX::Msg::MON_RF.value(), rf) + ubxBytes(UBX::Msg::NAV_STATUS.value(), status) + ubxBytes(UBX::Msg::INF_WARNING.value(), "txbuf alloc"));
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Activity);
    verifyExpectedLogMessage();
    send(link, toByteArray(ubxNavigationEpoch(ubxFix3D(), 1000)));
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports.first().jamming.state, GPSIntegrityReport::JammingState::Critical);
    QCOMPARE(reports.first().spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(reports.first().antenna.state, GPSIntegrityReport::AntennaState::Open);
    QVERIFY(reports.first().outputOverflowUs > 0);

    // The UBX diagnostics are still fresh when NMEA takes over.
    clock.advanceBy(std::chrono::microseconds(Passive::SOURCE_TIMEOUT).count());
    send(link, nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(reports.size(), 2);
    QCOMPARE(reports.last().jamming.state, GPSIntegrityReport::JammingState::Unknown);
    QCOMPARE(reports.last().spoofing.state, GPSIntegrityReport::SpoofingState::Unknown);
    QCOMPARE(reports.last().antenna.state, GPSIntegrityReport::AntennaState::Unknown);
    QCOMPARE(reports.last().outputOverflowUs, 0);
}

void GPSDriverTest::_heading()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    double heading = 0;
    GPSDriverSinks sinks;
    sinks.onPosition = [&](const auto& fix) { heading = fix.navigation.headingDegrees; };
    GPSDriver driver(GPSType::passive, link, {.baudRate = 115200}, std::move(sinks), clock.source());
    QVERIFY(driver.configure());
    const auto headingAfter = [&](const char* sentence) {
        clock.advanceBy(1s);
        const QByteArray gga = nmeaBytes("GPGGA,,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
        send(link, sentence ? nmeaBytes(sentence) + gga : gga);
        (void) driver.receiveOutcome(0ms);
        return heading;
    };
    QVERIFY(std::isnan(headingAfter(nullptr)));
    QCOMPARE(headingAfter("GNHDT,360.0,T"), 0);
    QCOMPARE(headingAfter("GNHDT,90.5,T"), 90.5);
    // One missed sentence keeps the heading, and two do not.
    QCOMPARE(headingAfter(nullptr), 90.5);
    QVERIFY(std::isnan(headingAfter(nullptr)));
    QCOMPARE(headingAfter("GNHDT,90.5,T"), 90.5);
    QVERIFY(std::isnan(headingAfter("GNHDT,,T")));
}

void GPSDriverTest::_fixedTrimbleCorrectionsDuringActivation()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<AshtechReceiverModel> link(clock);
    link.faults.rules.push_back(reply(startsWith("$PASHS,RT3,1074"), ashtechPacket("PASHR,ACK") + rtcmMessage(1074)));
    bool valid = false;
    QByteArray forwarded;
    GPSDriverSinks sinks;
    sinks.onSurveyIn = [&](const auto& report) { valid = report.valid; };
    sinks.onRTCM = [&](const auto& frame) {
        QVERIFY(valid);
        forwarded = frame.bytes;
    };
    GPSDriver driver(GPSType::trimble, link, GoldenScenario::fixedBase(47, 8, 500, 1), sinks, clock.source());
    QVERIFY(driver.configure());
    // The first position triggers the fixed-base commands and enables RTCM.
    send(link, ashtechPacket("PASHR,POS,2,12,172814.0,3723.4,N,12202.2,W,18.9,0,90,10,0,1,1,1,1,"));
    QVERIFY(!driver.receiveOutcome(1s).terminal());
    QVERIFY(link.sent("$PASHS,RT3,1074"));
    QCOMPARE(forwarded, rtcmMessage(1074));
}

void GPSDriverTest::_rtcmActivationRejected()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, UBXReceiverModel::Receiver::F9P);
    auto& receiver = transport.model;
    GPSDriver driver(GPSType::ublox, transport, {.base = surveyInBase(2, 1s)}, {}, clock.source());
    QVERIFY(driver.configure());
    receiver.rejectRtcmActivation = true;
    QByteArray survey(40, '\0');
    (void) LittleEndian::write<uint32_t>(mutableBytesOf(survey), 8, 5);
    survey[36] = 1;
    receiver.queueFrame(0x01, 0x3b, survey);
    GPSReceiveResult result;
    for (int attempt = 0; attempt < 4; ++attempt) {
        result = driver.receiveOutcome(20ms);
        if (result.terminal()) {
            break;
        }
    }
    QCOMPARE(result.error, GPSProtocolError::Protocol);
    QCOMPARE(result.detail, QStringLiteral("u-blox receiver did not start RTCM output after the survey-in"));
    QVERIFY(result.terminal());
    QVERIFY(!receiver.readError());
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::Protocol);
    transport.cancel();
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::Protocol);
}

void GPSDriverTest::_configurationDeadline_data()
{
    QTest::addColumn<int>("capMs");
    QTest::addColumn<bool>("delayReturn");
    QTest::newRow("desktop-default") << 500 << false;
    QTest::newRow("short-transport-cap") << 20 << false;
    QTest::newRow("tcp-cap-command-deadline") << 5000 << false;
    QTest::newRow("expired-write") << 500 << true;
}

void GPSDriverTest::_configurationDeadline()
{
    QFETCH(int, capMs);
    QFETCH(bool, delayReturn);
    ConfigurationProbeTransport transport;
    transport.cap = std::chrono::milliseconds(capMs);
    transport.delayReturn = delayReturn;
    std::vector<GPSConfigurationEvidence> commands;
    GPSDriver driver(GPSType::ublox, transport, {.base = fixedBaseAt(47, 8, 500, 1)}, {}, transport.clock.source(), recordCommands(commands));
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Driver configuration failed"));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QVERIFY(transport.budgetMs > 0);
    QVERIFY(transport.budgetMs <= std::min(capMs, 250));
    if (delayReturn) {
        // A write that returns after its deadline still sends its whole frame; only the reply wait times out.
        QVERIFY(transport.boundedCalls >= 1);
        QVERIFY(!commands.empty());
        const auto& evidence = commands.front();
        QVERIFY(evidence.acceptedBytes > 0);
        QCOMPARE(evidence.writtenBytes, evidence.acceptedBytes);
    }
}

void GPSDriverTest::_configurationWriteEvidence_data()
{
    // GPSCommandChannelTest covers every write result; these show the driver reports the failed write's evidence.
    QTest::addColumn<GPSWriteResult>("result");
    QTest::newRow("error-after-write") << GPSWriteResult{GPSWriteStatus::Error, 6, 6};
    QTest::newRow("cancelled") << GPSWriteResult{GPSWriteStatus::Cancelled, 0, 0};
}

void GPSDriverTest::_configurationWriteEvidence()
{
    QFETCH(GPSWriteResult, result);
    result.detail = QStringLiteral("Configuration write failed: Gerät");
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    link.setWriteHandler([result](const QByteArray&, const ScriptedReceiver::WriteContext&) { return std::optional(result); });
    std::vector<GPSConfigurationEvidence> commands;
    GPSDriver driver(GPSType::ublox, link, {.base = fixedBaseAt(47, 8, 500, 1)}, {}, clock.source(), recordCommands(commands));
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Driver configuration failed"));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(driver.configurationError(), result.detail);
    QVERIFY(!commands.empty());
    for (const auto& command : commands) {
        QCOMPARE(command.outcome, result.status == GPSWriteStatus::Cancelled ? GPSCommandOutcome::Cancelled : GPSCommandOutcome::TransportError);
        QCOMPARE(command.acceptedBytes, result.acceptedBytes);
        QCOMPARE(command.writtenBytes, result.writtenBytes);
    }
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);
}

void GPSDriverTest::_surveyInspection()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, UBXReceiverModel::Receiver::F9P);
    GPSDriver other(GPSType::automatic, transport, {}, {}, clock.source());
    QVERIFY(!other.inspectSurvey());
    QVERIFY(transport.commands().empty());

    auto& receiver = transport.model;
    receiver.retainSurvey(329000, 900, 2500);
    int surveys = 0;
    GPSDriverSinks sinks;
    sinks.onSurveyIn = [&](const auto&) { ++surveys; };
    GPSDriver driver(GPSType::ublox, transport, {}, sinks, clock.source());
    const auto inspection = driver.inspectSurvey();
    QVERIFY(inspection && inspection->limits);
    QCOMPARE(inspection->duration, 329000s);
    QCOMPARE(inspection->limits->duration, 900s);
    QCOMPARE(inspection->limits->accuracyMeters, 0.25);
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);

    // An unanswered limits query must not borrow thresholds from the previous attempt.
    receiver.readbackReply = UBXReceiverModel::ReadbackReply::Timeout;
    const auto partial = driver.inspectSurvey();
    QVERIFY(partial && partial->active && !partial->limits);
    QCOMPARE(surveys, 0);
    QCOMPARE(receiver.configurationWrites, 0);
    QCOMPARE(receiver.surveyProbes, 2u);
}

void GPSDriverTest::_ubloxRoleTransition_data()
{
    QTest::addColumn<UBXReceiverModel::Receiver>("model");
    QTest::addColumn<bool>("fixed");
    QTest::newRow("M8P-fixed") << UBXReceiverModel::Receiver::M8PBase << true;
    QTest::newRow("M8P-survey") << UBXReceiverModel::Receiver::M8PBase << false;
    QTest::newRow("F9P-fixed") << UBXReceiverModel::Receiver::F9P << true;
    QTest::newRow("F9P-survey") << UBXReceiverModel::Receiver::F9P << false;
}

void GPSDriverTest::_ubloxRoleTransition()
{
    QFETCH(UBXReceiverModel::Receiver, model);
    QFETCH(bool, fixed);
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, model);
    auto& receiver = transport.model;
    receiver.retainSurvey(600, 180, 20000);
    {
        GPSReceiverConfig config{.base = fixed ? fixedBaseAt(47, 8, 500) : surveyInBase(2, 180s)};
        GPSDriver protectedBase(GPSType::ublox, transport, config, {}, clock.source());
        expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("A survey is already running"));
        QVERIFY(!protectedBase.configure());
        verifyExpectedLogMessage();
        QVERIFY(protectedBase.configurationNeedsConsent());
        QCOMPARE(receiver.surveyProbes, 1u);
        QVERIFY(receiver.modes.empty());
        QCOMPARE(receiver.configurationWrites, 0);
        QVERIFY(protectedBase.configurationError().contains(QStringLiteral("600 s")));
        QVERIFY(protectedBase.configurationError().contains(QStringLiteral("1.2500 m")));
        QVERIFY(protectedBase.configurationError().contains(QStringLiteral("180 s")));
        QVERIFY(protectedBase.configurationError().contains(QStringLiteral("2.0000 m")));
        QVERIFY(!receiver.gnssRestartedAt);
        QCOMPARE(receiver.retainedSurveyDuration, 600u);
        config.surveyAction = GPSSurveyAction::Replace;
        GPSDriverSinks sinks;
        GPSSurveyReport status;
        int corrections = 0;
        sinks.onSurveyIn = [&](const auto& report) { status = report; };
        sinks.onRTCM = [&](const auto&) { ++corrections; };
        GPSDriver base(GPSType::ublox, transport, config, sinks, clock.source());
        QVERIFY(base.configure());
        QCOMPARE(receiver.timeMode, fixed ? 2u : 1u);
        // An inactive NAV-SVIN says nothing about a fixed base.
        transport.queueReply(GoldenScenario::navSvin(1000, {}) + GoldenScenario::rtcm1005());
        QVERIFY(!base.receiveOutcome(100ms).terminal());
        QCOMPARE(status.valid, fixed);
        QCOMPARE(corrections, fixed ? 1 : 0);
        if (fixed) {
            QCOMPARE(receiver.fixedAccuracy, 0u);
            QVERIFY(receiver.gnssRestartedAt);
            QVERIFY(status.fixedCheck);
            QCOMPARE(status.fixedCheck->result, GPSFixedBaseCheck::Result::Unchecked);
        } else {
            QCOMPARE(receiver.retainedSurveyDuration, 0u);
            expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("A survey is already running"));
            QVERIFY(!base.configure());
            verifyExpectedLogMessage();
            QVERIFY(base.configurationNeedsConsent());
            QCOMPARE(receiver.starts, 1);
        }
    }
    // Destroying the driver leaves the receiver in its base role.
    QCOMPARE(receiver.timeMode, fixed ? 2u : 1u);
    QCOMPARE(receiver.navigationModel, 2u);
    QCOMPARE(receiver.resetCommands, 0);
    QVERIFY(receiver.wireValid);
}

void GPSDriverTest::_setUpPosition_data()
{
    using Receiver = UBXReceiverModel::Receiver;
    QTest::addColumn<Receiver>("model");
    QTest::addColumn<unsigned>("timeMode");
    QTest::addColumn<unsigned>("motionModel");
    QTest::addColumn<QList<uint32_t>>("unsupported");
    QTest::addColumn<QString>("error");
    const QList<uint32_t> usbOutput{UBX::Cfg::MSGOUT_UBX_NAV_PVT.port(UBX::MsgOutPort::USB).id};
    const QList<uint32_t> noRtk{UBX::Cfg::TMODE_MODE.id, UBX::Cfg::UART1INPROT_RTCM3X.id};
    const QList<uint32_t> noOutput = usbOutput + QList<uint32_t>{UBX::Cfg::MSGOUT_UBX_NAV_PVT.port(UBX::MsgOutPort::UART1).id};
    QTest::newRow("fixed-base") << Receiver::F9P << 2u << 2u << QList<uint32_t>() << QString();
    QTest::newRow("survey-base") << Receiver::F9P << 1u << 2u << QList<uint32_t>() << QString();
    // A motion model the user chose stays.
    QTest::newRow("no-output") << Receiver::F9P << 0u << 4u << QList<uint32_t>() << QString();
    QTest::newRow("without-rtk") << Receiver::M9N << 0u << 0u << noRtk << QString();
    QTest::newRow("without-usb") << Receiver::M10 << 0u << 0u << noRtk + usbOutput << QString();
    QTest::newRow("output-rejected") << Receiver::F9P << 0u << 0u << noOutput << QStringLiteral("did not accept position output");
    QTest::newRow("too-old") << Receiver::M8PBase << 2u << 2u << QList<uint32_t>() << QStringLiteral("too old");
}

void GPSDriverTest::_setUpPosition()
{
    using namespace UBX;
    QFETCH(UBXReceiverModel::Receiver, model);
    QFETCH(unsigned, timeMode);
    QFETCH(unsigned, motionModel);
    QFETCH(QList<uint32_t>, unsupported);
    QFETCH(QString, error);
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, model);
    auto& receiver = transport.model;
    receiver.timeMode = timeMode;
    receiver.navigationModel = motionModel;
    receiver.currentSettings[Cfg::NAVSPG_DYNMODEL.id] = motionModel;
    receiver.unsupportedKeys.assign(unsupported.cbegin(), unsupported.cend());
    const uint32_t stationOutput = Cfg::MSGOUT_RTCM_3X_TYPE1005.port(MsgOutPort::USB).id;
    receiver.currentSettings[stationOutput] = 1;
    for (const auto key : {Cfg::UART1OUTPROT_UBX.id, Cfg::UART1OUTPROT_NMEA.id, Cfg::USBOUTPROT_UBX.id, Cfg::USBOUTPROT_NMEA.id}) {
        receiver.currentSettings[key] = 1;
    }
    GPSDriver driver(GPSType::ublox, transport, {}, {}, clock.source());
    if (!error.isEmpty()) {
        expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(error));
    }
    QCOMPARE(driver.setUpPosition(), error.isEmpty());
    QVERIFY2(driver.configurationError().contains(error), qPrintable(driver.configurationError()));
    // It only prepares the receiver, for a passive session to listen to.
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);
    QCOMPARE(receiver.resetCommands, 0);
    // Without a navigation restart, a former base can go on reporting its old site.
    QCOMPARE(receiver.gnssRestartedAt.has_value(), timeMode && error.isEmpty());
    QVERIFY(receiver.wireValid);
    if (model == UBXReceiverModel::Receiver::M8PBase) {
        verifyExpectedLogMessage();
        QCOMPARE(receiver.configurationWrites, 0u);
        return;
    }
    QCOMPARE(receiver.timeMode, 0u);
    QCOMPARE(receiver.modes.size(), timeMode ? 1 : 0);
    QCOMPARE(receiver.navigationModel, motionModel == 2 ? 0u : motionModel);
    // Only a base has corrections of its own to stop.
    QCOMPARE(receiver.currentSettings[stationOutput], timeMode ? 0u : 1u);
    if (!error.isEmpty()) {
        verifyExpectedLogMessage();
        return;
    }
    for (const auto port : {MsgOutPort::UART1, MsgOutPort::USB}) {
        const auto output = Cfg::MSGOUT_UBX_NAV_PVT.port(port).id;
        const bool supported = !unsupported.contains(output);
        QCOMPARE(receiver.currentSettings[output], supported ? 1u : 0u);
        // NMEA stops only where UBX replaces it.
        const bool usb = port == MsgOutPort::USB;
        QCOMPARE(receiver.currentSettings[usb ? Cfg::USBOUTPROT_UBX.id : Cfg::UART1OUTPROT_UBX.id], 1u);
        QCOMPARE(receiver.currentSettings[usb ? Cfg::USBOUTPROT_NMEA.id : Cfg::UART1OUTPROT_NMEA.id], supported ? 0u : 1u);
    }
    QCOMPARE(receiver.currentSettings[Cfg::USBINPROT_RTCM3X.id], unsupported.isEmpty() ? 1u : 0u);
    QVERIFY(!receiver.currentSettings.contains(Cfg::UART1_BAUDRATE.id));
}

void GPSDriverTest::_cancelFixedBaseCheck_data()
{
    QTest::addColumn<UBXReceiverModel::Receiver>("model");
    QTest::newRow("M8P") << UBXReceiverModel::Receiver::M8PBase;
    QTest::newRow("F9P") << UBXReceiverModel::Receiver::F9P;
}

void GPSDriverTest::_cancelFixedBaseCheck()
{
    QFETCH(UBXReceiverModel::Receiver, model);
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<UBXReceiverModel> transport(clock, model);
    auto& receiver = transport.model;
    receiver.timeMode = 2;
    bool sentCorrection = false;
    int writesAtCancel = -1;
    // Let a correction arrive during the independent fix wait, then disconnect on the next read.
    transport.setReadHandler([&](uint8_t*, int, std::chrono::milliseconds) -> std::optional<GPSReadResult> {
        if (receiver.gnssRestartedAt && std::chrono::microseconds(clock.nowUs() - *receiver.gnssRestartedAt) >= UBX::Plan::GNSS_RESTART_SETTLE) {
            if (!sentCorrection) {
                transport.queueReply(GoldenScenario::rtcm1005());
                sentCorrection = true;
            } else if (!transport.hasQueuedReadData()) {
                writesAtCancel = transport.writes();
                transport.cancel();
            }
        }
        return std::nullopt;
    });
    GPSDriverSinks sinks;
    GPSSurveyReport status;
    int corrections = 0;
    sinks.onSurveyIn = [&](const auto& report) { status = report; };
    sinks.onRTCM = [&](const auto&) { ++corrections; };
    std::vector<GPSConfigurationEvidence> commands;
    GPSDriver driver(GPSType::ublox, transport, {.base = fixedBaseAt(47, 8, 500, 1)}, sinks, clock.source(), recordCommands(commands));
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Driver configuration failed"));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QVERIFY(!commands.empty());
    const auto& wait = commands.back();
    QCOMPARE(wait.command, QByteArray("UBX-NAV-PVT own position"));
    QCOMPARE(wait.outcome, GPSCommandOutcome::Cancelled);
    QVERIFY(status.fixedCheck && status.fixedCheck->result == GPSFixedBaseCheck::Result::Waiting);
    QVERIFY(!status.isComplete());
    QCOMPARE(transport.writes(), writesAtCancel);
    QCOMPARE(receiver.timeMode, 0u);
    QCOMPARE(receiver.rtcmEnables, 0u);
    QCOMPARE(corrections, 0);
}

void GPSDriverTest::_invalidConfiguration_data()
{
    // GPSReceiverConfigTest covers validation; these show the driver refuses an invalid base before any I/O.
    QTest::addColumn<GPSBaseStationConfig>("config");
    QTest::addColumn<QString>("message");
    QTest::newRow("zero-survey-accuracy") << surveyInBase(0, 180s) << QStringLiteral("Enter a valid survey-in accuracy and duration");
    QTest::newRow("missing-fixed-position") << GPSBaseStationConfig{.mode = GPSBaseStationConfig::Fixed{}} << QStringLiteral("Enter a valid fixed base position and accuracy");
}

void GPSDriverTest::_invalidConfiguration()
{
    QFETCH(GPSBaseStationConfig, config);
    QFETCH(QString, message);
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    GPSDriver driver(GPSType::ublox, link, GPSReceiverConfig{.base = config}, GPSDriverSinks{}, clock.source());
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(QRegularExpression::escape(message)));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(link.writes(), 0);
    QCOMPARE(link.baudChanges(), 0);
    QCOMPARE(link.reads(), 0);
    QCOMPARE(driver.receiveOutcome(10ms).error, GPSProtocolError::InvalidArgument);
}

void GPSDriverTest::_nativeConfigurationRejectedBeforeIo_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<GPSReceiverConfig>("config");
    QTest::addColumn<unsigned>("fixedBaud");
    QTest::addColumn<QString>("message");
    QTest::newRow("unknown-receiver") << 255 << GPSReceiverConfig{} << 0u << QStringLiteral("Unsupported GPS receiver type");
    QTest::newRow("passive-invalid-baud") << int(GPSType::passive) << GPSReceiverConfig{.baudRate = 1} << 0u << QStringLiteral("Select a valid serial baud rate");
    QTest::newRow("fixed-baud-mismatch") << int(GPSType::ublox) << GPSReceiverConfig{.base = surveyInBase(2, 180s), .baudRate = 38400} << 115200u
                                         << QStringLiteral("Selected baud rate differs from the transport's fixed baud rate");
}

void GPSDriverTest::_nativeConfigurationRejectedBeforeIo()
{
    QFETCH(int, type);
    QFETCH(GPSReceiverConfig, config);
    QFETCH(unsigned, fixedBaud);
    QFETCH(QString, message);
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    link.setFixedBaudrate(fixedBaud);
    GPSDriver driver(static_cast<GPSType>(type), link, config, {}, clock.source());
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(QRegularExpression::escape(message)));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::InvalidArgument);
    QCOMPARE(link.opens(), 0);
    QCOMPARE(link.writes(), 0);
    QCOMPARE(link.baudChanges(), 0);
    QCOMPARE(link.reads(), 0);
}

namespace {

/// A receiver that shows its family at once: u-blox with a queued NAV-PVT frame, Septentrio streaming SBF blocks.
struct AutomaticLink
{
    explicit AutomaticLink(GPSType type)
        : ublox(clock, UBXReceiverModel::Receiver::F9P)
        , septentrio(clock)
        , transport(type == GPSType::ublox ? static_cast<ReceiverBench&>(ublox) : septentrio)
    {
        transport.setFixedBaudrate(115200);
        if (type == GPSType::ublox) {
            ublox.model.queueFrame(0x01, 0x07, QByteArray(92, '\0'));
        } else {
            septentrio.model.streaming = true;
        }
    }

    GPSTestClock clock{GPSTestClock::START_US};
    ModelReceiver<UBXReceiverModel> ublox;
    ModelReceiver<SBFReceiverModel> septentrio;
    ReceiverBench& transport;
};

}  // namespace

void GPSDriverTest::_automaticDetection_data()
{
    QTest::addColumn<GPSType>("detected");
    QTest::addColumn<GPSReceiverConfig>("config");
    QTest::addColumn<QString>("error");
    QTest::addColumn<QString>("warning");

    const auto survey = surveyInBase(2, 180s);
    const auto averaging = averagingBase(60s);
    QTest::newRow("ublox") << GPSType::ublox << GPSReceiverConfig{.base = survey} << QString() << QString();
    // Consent is a permission: a family without persistent configuration ignores it.
    QTest::newRow("ublox-ignores-consent") << GPSType::ublox << GPSReceiverConfig{.base = survey, .allowPersistentChanges = true} << QString() << QString();
    GPSBaseStationConfig compact = survey;
    compact.compactObservations = true;
    QTest::newRow("septentrio-compact-falls-back") << GPSType::septentrio << GPSReceiverConfig{.base = compact} << QString()
                                                   << QStringLiteral("has no compact \\(MSM4\\) RTCM option");
    QTest::newRow("survey-action-receiver-changed")
        << GPSType::septentrio << GPSReceiverConfig{.base = survey, .surveyAction = GPSSurveyAction::Replace, .preferred = {GPSType::ublox, 38400}}
        << QStringLiteral("Detected Septentrio receiver: The selected survey action requires a compatible u-blox base") << QStringLiteral("requires a compatible u-blox base");
    QTest::newRow("septentrio-averaging-unsupported") << GPSType::septentrio << GPSReceiverConfig{.base = averaging}
                                                      << QStringLiteral("Detected Septentrio receiver does not support receiver-managed averaging")
                                                      << QStringLiteral("does not support receiver-managed averaging");
}

void GPSDriverTest::_automaticDetection()
{
    QFETCH(GPSType, detected);
    QFETCH(GPSReceiverConfig, config);
    QFETCH(QString, error);
    QFETCH(QString, warning);
    AutomaticLink link(detected);
    QList<GPSType> reported;
    int corrections = 0;
    GPSDriverSinks sinks;
    sinks.onRTCM = [&](const auto&) { ++corrections; };
    sinks.onReceiverDetected = [&](GPSType type) {
        reported.append(type);
        link.septentrio.model.streaming = false;
    };
    std::vector<GPSConfigurationEvidence> commands;
    GPSDriver driver(GPSType::automatic, link.transport, config, sinks, link.clock.source(), recordCommands(commands));
    if (!warning.isEmpty()) {
        expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(warning));
    }
    QCOMPARE(driver.configure(), error.isEmpty());
    if (!warning.isEmpty()) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(driver.configurationError(), error);
    QCOMPARE(reported, QList<GPSType>{detected});
    QCOMPARE(driver.configuredBaudRate(), error.isEmpty() ? 115200u : 0u);
    if (!error.isEmpty()) {
        // An unsupported request fails before any receiver command.
        QVERIFY(commands.empty());
        QVERIFY(link.transport.commands().isEmpty());
    } else {
        link.transport.queueReply(GoldenScenario::rtcm1005());
        QVERIFY(!driver.receiveOutcome(100ms).terminal());
        QCOMPARE(corrections, detected == GPSType::septentrio ? 1 : 0);
    }
}

void GPSDriverTest::_expectedReceiver_data()
{
    QTest::addColumn<GPSType>("detected");
    QTest::addColumn<GPSType>("type");
    QTest::addColumn<GPSKnownReceiver>("expected");
    QTest::addColumn<QString>("found");

    const GPSKnownReceiver zed{GPSType::ublox, QStringLiteral("ZED-F9P HPG 1.32")};
    const GPSKnownReceiver neo{GPSType::ublox, QStringLiteral("NEO-F9P HPGL1L5 1.40")};
    QTest::newRow("same") << GPSType::ublox << GPSType::automatic << zed << QString();
    QTest::newRow("updated-firmware") << GPSType::ublox << GPSType::ublox << GPSKnownReceiver{GPSType::ublox, QStringLiteral("ZED-F9P HPG 1.13")} << QString();
    QTest::newRow("identity-unknown") << GPSType::ublox << GPSType::automatic << GPSKnownReceiver{GPSType::ublox, {}} << QString();
    QTest::newRow("other-model") << GPSType::ublox << GPSType::automatic << neo << zed.identity;
    QTest::newRow("other-model-named-family") << GPSType::ublox << GPSType::ublox << neo << zed.identity;
    QTest::newRow("longer-model-name") << GPSType::ublox << GPSType::ublox << GPSKnownReceiver{GPSType::ublox, QStringLiteral("ZED-F9P-15B HPGL1L5 1.40")} << zed.identity;
    QTest::newRow("other-family") << GPSType::septentrio << GPSType::automatic << zed << QStringLiteral("Septentrio");
    QTest::newRow("other-family-without-identity") << GPSType::ublox << GPSType::automatic << GPSKnownReceiver{GPSType::septentrio, {}} << QStringLiteral("u-blox");
}

void GPSDriverTest::_expectedReceiver()
{
    QFETCH(GPSType, detected);
    QFETCH(GPSType, type);
    QFETCH(GPSKnownReceiver, expected);
    QFETCH(QString, found);
    AutomaticLink link(detected);
    GPSDriver driver(type, link.transport, {.base = surveyInBase(2, 180s), .expected = expected}, {}, link.clock.source());
    if (found.isEmpty()) {
        QVERIFY2(driver.configure(), qPrintable(driver.configurationError()));
        return;
    }
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(QStringLiteral("Found ") + QRegularExpression::escape(found)));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(driver.configurationFailure(), GPSConnectionError::DifferentReceiver);
    QCOMPARE(driver.configurationError(), gpsDifferentReceiverText(found, expected));
    QCOMPARE(link.ublox.model.configurationWrites, 0);
    QVERIFY(detected == GPSType::ublox || link.transport.commands().isEmpty());
}

void GPSDriverTest::_automaticFemtoFixedBase()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<FemtoReceiverModel> link(clock);
    link.detect(Dialect::Femto);
    link.setReceiverBaudrate(115200);
    GPSType detected = GPSType::automatic;
    QByteArray forwarded;
    GPSDriverSinks sinks;
    sinks.onReceiverDetected = [&](GPSType type) { detected = type; };
    sinks.onRTCM = [&](const auto& frame) { forwarded = frame.bytes; };
    GPSDriver driver(GPSType::automatic, link, GoldenScenario::fixedBase(47, 8, 500, 1, 115200), sinks, clock.source());
    QVERIFY2(driver.configure(), qPrintable(driver.configurationError()));
    QCOMPARE(detected, GPSType::femto);
    QVERIFY(link.sent("UNDULATION USER 0"));
    QVERIFY(link.sent("FIX POSITION"));
    send(link, GoldenScenario::rtcm1005());
    QCOMPARE(driver.receiveOutcome(100ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(forwarded, GoldenScenario::rtcm1005());
}

void GPSDriverTest::_automaticDetectionCancelled()
{
    AutomaticLink link(GPSType::ublox);
    link.transport.cancel();
    int reported = 0;
    GPSDriverSinks sinks;
    sinks.onReceiverDetected = [&](GPSType) { ++reported; };
    GPSDriver driver(GPSType::automatic, link.transport, {.base = surveyInBase(2, 180s)}, sinks, link.clock.source());
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Receiver detection failed"));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(driver.configurationError(), QStringLiteral("Receiver detection cancelled"));
    QVERIFY(driver.configurationFailure() != GPSConnectionError::DetectionFailed);
    QCOMPARE(reported, 0);
    QVERIFY(link.transport.commands().isEmpty());
}

void GPSDriverTest::_detectionFailure()
{
    for (const auto type : {GPSType::automatic, GPSType::passive, GPSType::ublox}) {
        AutomaticLink link(GPSType::ublox);
        link.transport.setFixedBaudrate(0);
        link.transport.setBaudrateHandler([](unsigned) -> std::optional<bool> { return false; });
        const auto base = type == GPSType::passive ? GPSBaseStationConfig{} : surveyInBase(2, 180s);
        GPSDriver driver(type, link.transport, {.base = base}, {}, link.clock.source());
        QCOMPARE(driver.configurationFailure(), GPSConnectionError::None);
        expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("detection failed|configuration failed"));
        QVERIFY(!driver.configure());
        verifyExpectedLogMessage();
        QCOMPARE(driver.configurationFailure(), GPSConnectionError::DetectionFailed);
        QVERIFY(link.transport.commands().isEmpty());
    }
}

void GPSDriverTest::_detectionSkipsRefusedRate()
{
    // A serial adapter that cannot run the first candidate rate stays usable at the next one.
    AutomaticLink link(GPSType::ublox);
    link.transport.setFixedBaudrate(0);
    link.transport.setReceiverBaudrate(38400);
    link.transport.setBaudrateEnforced(true);
    QList<unsigned> rates;
    link.transport.setBaudrateHandler([&rates](unsigned rate) -> std::optional<bool> {
        rates.append(rate);
        return rate == 115200 ? std::optional<bool>(false) : std::nullopt;
    });
    QList<GPSType> reported;
    GPSDriverSinks sinks;
    sinks.onReceiverDetected = [&](GPSType type) { reported.append(type); };
    GPSDriver driver(GPSType::automatic, link.transport, {.base = surveyInBase(2, 180s)}, sinks, link.clock.source());
    // Configuration then needs the refused rate and names it.
    const QString error = QStringLiteral("Detected u-blox receiver at 38400 baud: The link cannot run at 115200 baud");
    expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression(QRegularExpression::escape(error)));
    QVERIFY(!driver.configure());
    verifyExpectedLogMessage();
    QCOMPARE(reported, QList<GPSType>{GPSType::ublox});
    QCOMPARE(rates.mid(0, 2), (QList<unsigned>{115200, 38400}));
    QCOMPARE(driver.configurationError(), error);
}

void GPSDriverTest::_mismatchHint_data()
{
    QTest::addColumn<GPSType>("type");
    QTest::addColumn<GPSType>("receiver");
    QTest::addColumn<QString>("error");

    QTest::newRow("trimble-on-ublox") << GPSType::trimble << GPSType::ublox
                                      << QStringLiteral(
                                             "No Trimble receiver answered at 115200 baud. UBX frames were received; "
                                             "this looks like a u-blox receiver");
    QTest::newRow("femto-on-septentrio") << GPSType::femto << GPSType::septentrio
                                         << QStringLiteral(
                                                "No Femtomes receiver answered at 115200 baud. Septentrio command replies were received; this looks "
                                                "like a Septentrio receiver");
    QTest::newRow("ublox-on-ublox") << GPSType::ublox << GPSType::ublox << QString();
}

void GPSDriverTest::_mismatchHint()
{
    QFETCH(GPSType, type);
    QFETCH(GPSType, receiver);
    QFETCH(QString, error);
    AutomaticLink link(receiver);
    link.septentrio.model.streaming = false;
    const GPSReceiverConfig config{.base = fixedBaseAt(47.123, 8.456, 500)};
    GPSDriver driver(type, link.transport, config, {}, link.clock.source());
    if (!error.isEmpty()) {
        expectLogMessage("GPS.GPSDriver", QtWarningMsg, QRegularExpression("Driver configuration failed"));
    }
    QCOMPARE(driver.configure(), error.isEmpty());
    if (!error.isEmpty()) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(driver.configurationError(), error);
    QVERIFY(!driver.configurationError().contains(QStringLiteral("47.123")));
    QVERIFY(!driver.configurationNeedsConsent());
}

void GPSDriverTest::_satelliteExpiry_data()
{
    QTest::addColumn<bool>("positionTraffic");
    QTest::newRow("idle") << false;
    QTest::newRow("position-only-traffic") << true;
}

void GPSDriverTest::_satelliteExpiry()
{
    QFETCH(bool, positionTraffic);
    const QByteArray position = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n";
    const QByteArray nextPosition = "$GPGGA,123520,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*4D\r\n";
    const QByteArray satellites = "$GPGSV,1,1,01,01,10,20,30*79\r\n";
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    GPSSatelliteReport latest;
    int unavailableReports = 0;
    bool viewCoverageSeen = false;
    GPSDriverSinks sinks;
    sinks.onSatelliteInfo = [&](const GPSSatelliteReport& report) {
        latest = report;
        if (report.inView) {
            viewCoverageSeen = true;
        } else if (viewCoverageSeen) {
            ++unavailableReports;
        }
    };
    GPSDriver driver(GPSType::passive, link, {.baudRate = 115200}, std::move(sinks), clock.source());
    QVERIFY(driver.configure());
    const uint64_t receivedAtUs = clock.nowUs();
    send(link, satellites + position);
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(latest.inView, std::optional<int>{1});
    QVERIFY(latest.timestampUs != 0);
    QCOMPARE(unavailableReports, 0);

    // A slow receiver may send GSV every sixth second, followed by up to one second of assembly.
    clock.advanceTo(receivedAtUs + 7'000'000);
    const auto previous = latest;
    send(link, positionTraffic ? position : QByteArray{});
    (void) driver.receiveOutcome(0ms);
    QCOMPARE(unavailableReports, 0);
    QCOMPARE(latest.satellites.size(), 1);
    QCOMPARE(latest.satellites.constData(), previous.satellites.constData());

    // The view lasts the shared freshness window, whether or not positions keep arriving.
    const uint64_t expiresAtUs = receivedAtUs + static_cast<uint64_t>(std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count());
    const GPSReceiveLiveness traffic = positionTraffic ? GPSReceiveLiveness::Data : GPSReceiveLiveness::Idle;
    clock.advanceTo(expiresAtUs - 1);
    send(link, positionTraffic ? position : QByteArray{});
    QCOMPARE(driver.receiveOutcome(0ms).liveness, traffic);
    QCOMPARE(unavailableReports, 0);
    clock.advanceTo(expiresAtUs);
    send(link, positionTraffic ? position : QByteArray{});
    const auto result = driver.receiveOutcome(0ms);
    QCOMPARE(unavailableReports, 1);
    QCOMPARE(latest.timestampUs, uint64_t{0});
    QVERIFY(latest.satellites.isEmpty());
    QVERIFY(latest.constellations.isEmpty());
    QVERIFY(!latest.inView);
    QCOMPARE(result.liveness, traffic);
    if (!positionTraffic) {
        QVERIFY(!latest.used);
        QCOMPARE(result.updates, GPSReceiveUpdates{});
    }
    std::optional<GPSReadResult> readFailure;
    link.setReadHandler([&readFailure](uint8_t*, int, std::chrono::milliseconds) { return readFailure; });
    link.clearReplies();
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Idle);
    QCOMPARE(unavailableReports, 1);

    send(link, satellites + nextPosition);
    QCOMPARE(driver.receiveOutcome(0ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(latest.inView, std::optional<int>{1});
    QVERIFY(latest.timestampUs != 0);
    QCOMPARE(link.writes(), 0);
}

void GPSDriverTest::_satelliteUsageSources()
{
    GPSTestClock clock(GPSTestClock::START_US);
    ModelReceiver<ScriptedReceiver::Model> link(clock);
    std::vector<std::optional<int>> used;
    GPSSatelliteReport latest;
    GPSDriverSinks sinks;
    sinks.onSatelliteInfo = [&](const GPSSatelliteReport& report) {
        used.push_back(report.used);
        latest = report;
    };
    GPSDriver driver(GPSType::passive, link, {.baudRate = 115200}, std::move(sinks), clock.source());
    QVERIFY(driver.configure());
    // Each epoch's GGA counts twelve satellites used, while its GSA lists three.
    for (int epoch = 0; epoch < 4; ++epoch) {
        const QByteArray time = QByteArray::number(123519 + epoch);
        for (const QByteArray& sentence : {"GPGGA," + time + ",4807.038,N,01131.000,E,1,12,0.9,545.4,M,46.9,M,,", QByteArray("GPGSA,A,3,01,02,03,,,,,,,,,,1.0,0.8,0.6"),
                                           QByteArray("GPGSV,1,1,04,01,10,20,30,02,20,30,40,03,30,40,50,04,40,50,60")}) {
            send(link, nmeaBytes(sentence));
            QCOMPARE(driver.receiveOutcome(20ms).error, GPSProtocolError::None);
        }
        clock.advanceBy(1000000);
    }
    // The first complete view replaces the count-only GGA fallback.
    QCOMPARE(used, (std::vector<std::optional<int>>{12, 3, 3, 3}));

    // Lose and regain the fix within one GSA burst, with no constellation ID on the loss.
    send(link, nmeaBytes("GPGSA,A,3,01,02,03,,,,,,,,,,1.0,0.8,0.6"));
    QCOMPARE(driver.receiveOutcome(20ms).error, GPSProtocolError::None);
    clock.advanceBy(10ms);
    send(link, nmeaBytes("GNGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6"));
    QCOMPARE(driver.receiveOutcome(20ms).error, GPSProtocolError::None);
    QCOMPARE(latest.used, std::optional<int>{0});
    QCOMPARE(latest.inView, std::optional<int>{4});
    QCOMPARE(latest.satellites.size(), 4);
    for (const auto& satellite : latest.satellites) {
        QVERIFY(!satellite.used());
    }
    clock.advanceBy(10ms);
    send(link, nmeaBytes("GPGSA,A,3,04,,,,,,,,,,,,1.0,0.8,0.6"));
    QCOMPARE(driver.receiveOutcome(20ms).error, GPSProtocolError::None);
    clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    QCOMPARE(driver.receiveOutcome(0ms).error, GPSProtocolError::None);
    QCOMPARE(latest.used, std::optional<int>{1});
    QCOMPARE(latest.satellites.size(), 4);
    for (const auto& satellite : latest.satellites) {
        QCOMPARE(satellite.used(), satellite.id == 4);
    }
}

void GPSDriverTest::_gnsSatelliteUsage()
{
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    const auto receipt = stream.clock.nowUs();
    stream.epoch(nmeaBytes("GPGNS,123519,4807.038,N,01131.000,E,AN,05,0.9,100.0,10.0,,"));
    QCOMPARE(stream.latest.used, std::optional<int>{5});
    QVERIFY(!stream.latest.positionUsage);
    // The first position has already been published when the combined count arrives.
    stream.epoch(nmeaBytes("GNGNS,123519,4807.038,N,01131.000,E,AA,14,0.9,100.0,10.0,,"));
    QCOMPARE(stream.latest.used, std::optional<int>{14});
    QVERIFY(stream.latest.positionUsage);
    QCOMPARE(stream.latest.positionUsage->positionTimestampUs, receipt);
    QCOMPARE(stream.latest.positionUsage->satellitesUsed, 14);
    QCOMPARE(stream.positions, 1);

    const auto views = nmeaBytes("GNGSV,1,1,02,01,10,010,38,65,30,010,22");
    const auto gps = nmeaBytes("GNGSA,A,3,01,,,,,,,,,,,,1.0,0.8,0.6,1");
    const auto glonass = nmeaBytes("GNGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6,2");
    stream.epoch(views + gps + glonass);
    QCOMPARE(stream.latest.used, std::optional<int>{2});
    QVERIFY(!stream.latest.positionUsage);
    stream.epoch(nmeaBytes("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,1"));
    QCOMPARE(stream.positions, 1);
    QCOMPARE(stream.latest.used, std::optional<int>{1});
    QCOMPARE(stream.latest.satellites.size(), 2);
    QCOMPARE(stream.latest.satellites.first().use, GPSSatellite::Use::Unused);
    QCOMPARE(stream.latest.satellites.last().use, GPSSatellite::Use::Used);
}

void GPSDriverTest::_unchangedSatelliteCountAfterSilence()
{
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    const auto start = stream.clock.nowUs();
    const auto fix = [&](int seconds) {
        stream.clock.advanceTo(start + std::chrono::microseconds(std::chrono::seconds(seconds)).count());
        stream.epoch(nmeaBytes("GNGNS," + QByteArray::number(123500 + seconds) + ",4807.038,N,01131.000,E,AAAANN,32,0.9,100.0,10.0,,"));
    };
    fix(0);
    fix(4);
    fix(8);
    QCOMPARE(stream.satelliteReports, 1);
    QCOMPARE(stream.latest.used, std::optional<int>{32});

    // Seven seconds clears the receiver display while the driver's satellite cache is still fresh.
    fix(15);
    QCOMPARE(stream.satelliteReports, 2);
    QCOMPARE(stream.latest.used, std::optional<int>{32});
    fix(16);
    QCOMPARE(stream.satelliteReports, 2);
    QCOMPARE(stream.positions, 5);
}

void GPSDriverTest::_satelliteUsageOrder_data()
{
    QTest::addColumn<QByteArray>("burst");
    QTest::addColumn<bool>("recovered");
    const auto used = nmeaBytes("GPGSA,A,3,02,,,,,,,,,,,,1.0,0.8,0.6");
    const auto loss = nmeaBytes("GNGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6");
    QTest::newRow("loss-then-usage") << loss + used << true;
    QTest::newRow("usage-then-loss") << used + loss << false;
    QTest::newRow("loss-recovery-loss") << loss + used + loss << false;
    QTest::newRow("usage-then-gga-loss") << used + nmeaBytes("GPGGA,123530,,,,,0,00,99.99,,,,,,") << false;
    QTest::newRow("usage-then-gns-loss") << used + nmeaBytes("GNGNS,123530,,,,,NNN,00,,,,,") << false;
    QTest::newRow("gga-loss-usage-gns-loss") << nmeaBytes("GPGGA,123530,,,,,0,00,99.99,,,,,,") + used + nmeaBytes("GNGNS,123530,,,,,NNN,00,,,,,") << false;
    QTest::newRow("gns-loss-usage-gga-loss") << nmeaBytes("GNGNS,123530,,,,,NNN,00,,,,,") + used + nmeaBytes("GPGGA,123530,,,,,0,00,99.99,,,,,,") << false;
    QTest::newRow("usage-then-untimed-loss") << used + nmeaBytes("GPGGA,,,,,,0,00,99.99,,,,,,") << false;
}

void GPSDriverTest::_satelliteUsageOrder()
{
    QFETCH(QByteArray, burst);
    QFETCH(bool, recovered);
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    stream.epoch(nmeaBytes("GPGSV,1,1,02,01,10,20,30,02,20,30,40") + burst);
    const auto& latest = stream.latest;
    QCOMPARE(latest.used, std::optional<int>{recovered ? 1 : 0});
    QCOMPARE(latest.satellites.size(), 2);
    QCOMPARE(latest.satellites.first().use, GPSSatellite::Use::Unused);
    QCOMPARE(latest.satellites.last().use, recovered ? GPSSatellite::Use::Used : GPSSatellite::Use::Unused);
}

void GPSDriverTest::_repeatedSatelliteLoss()
{
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    const auto loss = nmeaBytes("GNGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6");
    const auto recovery = nmeaBytes("GPGSA,A,3,02,,,,,,,,,,,,1.0,0.8,0.6");
    const auto epoch = [&](const QByteArray& bytes, int used) {
        stream.epoch(bytes);
        const auto& latest = stream.latest;
        QCOMPARE(latest.used, std::optional<int>{used});
        QCOMPARE(latest.satellites.size(), 1);
        QCOMPARE(latest.satellites.first().use, used ? GPSSatellite::Use::Used : GPSSatellite::Use::Unused);
    };
    epoch(nmeaBytes("GPGSV,1,1,01,02,20,30,40") + recovery, 1);
    epoch(loss, 0);
    epoch(recovery, 1);
    epoch(loss, 0);
    epoch(loss, 0);
    // GSA membership can recover without a new navigation epoch.
    QCOMPARE(stream.positions, 1);
}

void GPSDriverTest::_combinedSatelliteReports_data()
{
    QTest::addColumn<QByteArrayList>("epochs");
    QTest::addColumn<int>("gpsUsed");
    QTest::addColumn<int>("glonassUsed");
    QTest::addColumn<int>("inView");

    const auto both = nmeaBytes("GNGSV,1,1,02,01,10,010,38,65,30,010,22");
    const auto gps = nmeaBytes("GNGSV,1,1,01,01,10,010,38");
    const auto empty = nmeaBytes("GNGSV,1,1,00");
    const auto glonass = nmeaBytes("GLGSV,1,1,01,65,30,010,22");
    const auto used = nmeaBytes("GNGSA,A,3,01,65,,,,,,,,,,,1.0,0.8,0.6");
    const auto usedGps = nmeaBytes("GNGSA,A,3,01,,,,,,,,,,,,1.0,0.8,0.6");
    const auto onlyGlonass = nmeaBytes("GNGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6");
    const auto noneUsed = nmeaBytes("GNGSA,A,3,,,,,,,,,,,,,1.0,0.8,0.6");
    const auto usedGlonass = nmeaBytes("GLGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6");
    const auto scoped = nmeaBytes("GNGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6,2");
    QTest::newRow("shorter-view") << QByteArrayList{both, gps} << -1 << -1 << 1;
    QTest::newRow("empty-view") << QByteArrayList{both, empty} << -1 << -1 << 0;
    QTest::newRow("initial-empty-view") << QByteArrayList{empty} << -1 << -1 << 0;
    QTest::newRow("partial-view") << QByteArrayList{both, nmeaBytes("GNGSV,2,1,05,01,10,010,38,02,20,030,40,03,30,040,50,04,40,050,60")} << -1 << -1 << 2;
    QTest::newRow("incomplete-second-signal")
        << QByteArrayList{both, nmeaBytes("GNGSV,1,1,01,01,10,010,38,1") + nmeaBytes("GNGSV,2,1,05,65,30,010,22,66,20,110,48,67,20,110,48,68,20,110,48,6")} << -1 << -1 << 2;
    QTest::newRow("different-signals") << QByteArrayList{both, nmeaBytes("GNGSV,1,1,01,01,10,010,38,1") + nmeaBytes("GNGSV,1,1,01,65,30,010,22,6")} << -1 << -1 << 2;
    QTest::newRow("shorter-usage") << QByteArrayList{both + used, usedGps} << 1 << 0 << 2;
    QTest::newRow("empty-usage") << QByteArrayList{both + used, noneUsed} << 0 << 0 << 2;
    QTest::newRow("split-usage") << QByteArrayList{both + used, usedGps + onlyGlonass} << 1 << 1 << 2;
    QTest::newRow("disjoint-usage-next-cycle") << QByteArrayList{usedGps + both + onlyGlonass} << 0 << 1 << 2;
    QTest::newRow("empty-usage-next-cycle") << QByteArrayList{used + both + noneUsed} << 0 << 0 << 2;
    QTest::newRow("independent-view") << QByteArrayList{both, glonass, gps} << -1 << -1 << 2;
    QTest::newRow("independent-usage") << QByteArrayList{both + used, usedGlonass, usedGps} << 1 << 1 << 2;
    QTest::newRow("system-id") << QByteArrayList{both + used, scoped, usedGps} << 1 << 1 << 2;
    QTest::newRow("mixed-same-epoch") << QByteArrayList{both + used + glonass + usedGlonass, gps + usedGps} << 1 << 1 << 2;
    QTest::newRow("view-and-usage-independent") << QByteArrayList{both + used, glonass, gps + usedGps} << 1 << 0 << 2;
}

void GPSDriverTest::_combinedSatelliteReports()
{
    QFETCH(QByteArrayList, epochs);
    QFETCH(int, gpsUsed);
    QFETCH(int, glonassUsed);
    QFETCH(int, inView);
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    for (const auto& bytes : epochs) {
        stream.epoch(bytes);
    }
    const auto& latest = stream.latest;
    QCOMPARE(latest.inView, std::optional<int>{inView});
    QCOMPARE(latest.satellites.size(), inView);
    QCOMPARE(latest.constellations.size(), inView);
    if (gpsUsed >= 0) {
        QCOMPARE(latest.used, std::optional<int>{gpsUsed + glonassUsed});
    }
    for (int index = 0; index < inView; ++index) {
        const auto& satellite = latest.satellites[index];
        QCOMPARE(satellite.constellation, index == 0 ? GPSConstellation::GPS : GPSConstellation::GLONASS);
        const int expected = index == 0 ? gpsUsed : glonassUsed;
        QCOMPARE(latest.constellations[index].usedCount(), expected);
        QCOMPARE(satellite.useKnown(), expected >= 0);
        QCOMPARE(satellite.used(), expected > 0);
    }
}

void GPSDriverTest::_overlappingSatelliteReports_data()
{
    QTest::addColumn<bool>("sameEpoch");
    QTest::newRow("same-epoch") << true;
    QTest::newRow("separate-epochs") << false;
}

void GPSDriverTest::_overlappingSatelliteReports()
{
    QFETCH(bool, sameEpoch);
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    const auto scoped = nmeaBytes("GLGSV,1,1,01,66,20,110,48") + nmeaBytes("GLGSA,A,3,66,,,,,,,,,,,,1.0,0.8,0.6");
    const auto combined = nmeaBytes("GNGSV,1,1,02,01,10,010,38,65,30,010,22") + nmeaBytes("GNGSA,A,3,01,65,,,,,,,,,,,1.0,0.8,0.6");
    const auto start = stream.clock.nowUs();
    if (sameEpoch) {
        stream.epoch(scoped + combined);
    } else {
        stream.epoch(scoped);
        stream.epoch(combined);
    }
    const auto& latest = stream.latest;
    QCOMPARE(latest.inView, std::optional<int>{2});
    QCOMPARE(latest.used, std::optional<int>{2});
    QCOMPARE(latest.satellites.size(), 2);
    QCOMPARE(latest.satellites.last().id, 2);
    stream.epoch(nmeaBytes("GNGSV,1,1,01,01,10,010,38") + nmeaBytes("GNGSA,A,3,01,,,,,,,,,,,,1.0,0.8,0.6"));
    QCOMPARE(latest.inView, std::optional<int>{2});
    QCOMPARE(latest.used, std::optional<int>{2});
    QCOMPARE(latest.satellites.size(), 2);
    QCOMPARE(latest.satellites.last().constellation, GPSConstellation::GLONASS);
    QCOMPARE(latest.satellites.last().id, 2);
    QVERIFY(latest.satellites.last().used());

    // The later combined report must not extend the lifetime of the independent observation.
    stream.clock.advanceTo(start + std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count());
    QCOMPARE(stream.driver.receiveOutcome(0ms).error, GPSProtocolError::None);
    QCOMPARE(latest.inView, std::optional<int>{1});
    QCOMPARE(latest.used, std::optional<int>{1});
    QCOMPARE(latest.satellites.size(), 1);
    QCOMPARE(latest.satellites.first().constellation, GPSConstellation::GPS);
}

void GPSDriverTest::_combinedSatelliteFallback()
{
    SatelliteStream stream;
    QVERIFY(stream.driver.configure());
    const auto start = stream.clock.nowUs();
    stream.epoch(nmeaBytes("GLGSV,1,1,01,66,20,110,48") + nmeaBytes("GLGSA,A,3,66,,,,,,,,,,,,1.0,0.8,0.6"));
    stream.epoch(nmeaBytes("GNGSV,1,1,01,65,30,010,22") + nmeaBytes("GNGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6"));
    QCOMPARE(stream.latest.satellites.size(), 1);
    QCOMPARE(stream.latest.satellites.first().id, 2);
    stream.clock.advanceTo(start + std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count());
    QCOMPARE(stream.driver.receiveOutcome(0ms).error, GPSProtocolError::None);
    QCOMPARE(stream.latest.satellites.size(), 1);
    QCOMPARE(stream.latest.satellites.first().id, 1);
    QVERIFY(stream.latest.satellites.first().used());
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSDriverTest)
