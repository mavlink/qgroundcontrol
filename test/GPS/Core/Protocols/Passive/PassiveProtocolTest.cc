#include "PassiveProtocolTest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "GPSDecodedData.h"
#include "GPSProtocolRuntime.h"
#include "GPSReceiverFamilies.h"
#include "NMEASatellites.h"
#include "Protocols/Support/GPSProtocolTestBase.h"
#include "Protocols/Support/ReceiverBench.h"
#include "Protocols/Support/SBFReceiverModel.h"
#include "Protocols/Support/UnicoreReceiverModel.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

/// The protocols a passive input reported its positions to come from, in order.
std::vector<GPSType> inputProtocols(const EventLog& log)
{
    std::vector<GPSType> result;
    for (const auto& input : log.reports<GPSInputProtocol>()) {
        result.push_back(input.family);
    }
    return result;
}

/// The passive family on the runtime, with a link that counts every operation and never delivers data.
struct Receiver : LoggedRuntime
{
    explicit Receiver(GPSTestClock& testClock)
        : LoggedRuntime(Passive::FAMILY, _link(this, testClock))
        , clock(testClock)
    {}

    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    void feed(std::string_view text) { (void) runtime.consume({reinterpret_cast<const uint8_t*>(text.data()), text.size()}); }

    void consume(std::span<const uint8_t> bytes) { (void) runtime.consume(bytes); }

    void feed(const QByteArray& bytes) { (void) runtime.consume({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())}); }

    std::vector<GPSType> inputs() const { return inputProtocols(*this); }

    GPSTestClock& clock;
    int writes = 0;
    int reads = 0;
    unsigned baud = 0;
    GPSReadStatus readStatus = GPSReadStatus::TimedOut;
    GPSBaudStatus baudStatus = GPSBaudStatus::Configured;

private:
    static GPSRuntimeIO _link(Receiver* self, GPSTestClock& clock)
    {
        clock.reset(GPSTestClock::START_US);
        GPSRuntimeIO io = makeGPSRuntimeTestIO(clock);
        io.write = [self](std::span<const uint8_t> bytes, GPSDeadline) {
            ++self->writes;
            return GPSWriteResult{GPSWriteStatus::Completed, int(bytes.size()), int(bytes.size())};
        };
        io.read = [self, &clock](std::span<uint8_t>, GPSDeadline deadline) {
            ++self->reads;
            clock.advanceTo(deadline.untilUs);
            return GPSReadResult{self->readStatus};
        };
        io.setBaudrate = [self](unsigned value) {
            self->baud = value;
            return self->baudStatus;
        };
        return io;
    }
};

/// The passive family on a link whose receiver sends its stream at one rate and line noise at every other, in a read
/// every 100 ms. The link counts every write.
struct ListenedReceiver : LoggedRuntime
{
    static constexpr auto READ_INTERVAL = 100ms;

    ListenedReceiver(GPSTestClock& testClock, unsigned receiverRate, QByteArray receiverStream)
        : LoggedRuntime(Passive::FAMILY, _link(this, testClock))
        , clock(testClock)
        , rate(receiverRate)
        , stream(std::move(receiverStream))
    {}

    ListenedReceiver(const ListenedReceiver&) = delete;
    ListenedReceiver& operator=(const ListenedReceiver&) = delete;

    /// Listens for the receiver's rate. @return the rate found, or zero.
    unsigned listen(unsigned preferredBaud = 0)
    {
        unsigned baud = 0;
        const uint64_t start = clock.nowUs();
        const bool found = runtime.configure({.preferredBaud = preferredBaud}, baud);
        elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::microseconds(clock.nowUs() - start));
        return found ? baud : 0;
    }

    GPSTestClock& clock;
    unsigned rate;
    QByteArray stream;
    /// What arrives at every other rate: the start of an RTCM3 frame of the greatest length, which a window of these
    /// reads does not fill. A framer left inside it would take what arrives at the next rate.
    QByteArray noise = QByteArray::fromHex("d303ff") + QByteArray(30, 'U');
    /// The rates the link refuses.
    std::vector<unsigned> unsupported;
    /// The rates the link was set to, in order.
    std::vector<unsigned> rates;
    GPSReadStatus failure = GPSReadStatus::TimedOut;
    std::chrono::milliseconds elapsed{0};
    int writes = 0;

private:
    static GPSRuntimeIO _link(ListenedReceiver* self, GPSTestClock& clock)
    {
        constexpr uint64_t READ_INTERVAL_US = std::chrono::microseconds(READ_INTERVAL).count();
        clock.reset(GPSTestClock::START_US);
        GPSRuntimeIO io = makeGPSRuntimeTestIO(clock);
        io.write = [self](std::span<const uint8_t> bytes, GPSDeadline) {
            ++self->writes;
            return GPSWriteResult{GPSWriteStatus::Completed, int(bytes.size()), int(bytes.size())};
        };
        io.read = [self, &clock](std::span<uint8_t> buffer, GPSDeadline deadline) {
            if (self->failure != GPSReadStatus::TimedOut) {
                return GPSReadResult{self->failure};
            }
            const QByteArray& bytes = self->rates.back() == self->rate ? self->stream : self->noise;
            if (bytes.isEmpty() || clock.nowUs() + READ_INTERVAL_US > deadline.untilUs) {
                clock.advanceTo(deadline.untilUs);
                return GPSReadResult{GPSReadStatus::TimedOut};
            }
            clock.advanceBy(READ_INTERVAL_US);
            const auto count = std::min(buffer.size(), static_cast<size_t>(bytes.size()));
            std::copy_n(bytes.cbegin(), count, buffer.begin());
            return GPSReadResult{GPSReadStatus::Data, static_cast<int>(count)};
        };
        io.setBaudrate = [self](unsigned value) {
            if (std::ranges::find(self->unsupported, value) != self->unsupported.end()) {
                return GPSBaudStatus::Unsupported;
            }
            self->rates.push_back(value);
            return GPSBaudStatus::Configured;
        };
        return io;
    }
};

const std::vector<unsigned> LISTEN_RATES(Passive::LISTEN_RATES.begin(), Passive::LISTEN_RATES.end());

void configuration(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    Receiver receiver(clock);
    auto& runtime = receiver.runtime;
    GPSConfig config;
    unsigned baud = 115200;
    QVERIFY(runtime.configure(config, baud));
    QVERIFY(runtime.receiverReady());
    QCOMPARE(receiver.baud, 115200);
    QCOMPARE(runtime.receive(10ms), GPSReceiveUpdates{});
    QCOMPARE(runtime.error(), GPSProtocolError::None);
    receiver.readStatus = GPSReadStatus::Cancelled;
    QCOMPARE(runtime.receive(10ms), GPSReceiveUpdates{});
    QCOMPARE(runtime.error(), GPSProtocolError::Cancelled);
    const auto reads = receiver.reads;
    QCOMPARE(runtime.receive(10ms), GPSReceiveUpdates{});
    QCOMPARE(runtime.error(), GPSProtocolError::Cancelled);
    QCOMPARE(receiver.reads, reads);
    QCOMPARE(receiver.writes, 0);
    receiver.baudStatus = GPSBaudStatus::Error;
    QVERIFY(!runtime.configure(config, baud));
    QVERIFY(!runtime.receiverReady());
    QCOMPARE(runtime.error(), GPSProtocolError::Transport);
    QCOMPARE(runtime.errorDetail(), QStringLiteral("Cannot set the receiver link to 115200 baud"));
    receiver.baudStatus = GPSBaudStatus::Cancelled;
    const auto warnings = log.warnings().size();
    QVERIFY(!runtime.configure(config, baud));
    QCOMPARE(runtime.error(), GPSProtocolError::Cancelled);
    // A requested stop is not a link fault worth a warning.
    QCOMPARE(log.warnings().size(), warnings);
    QCOMPARE(receiver.writes, 0);
}

void navigation(GPSTestClock& clock)
{
    Receiver receiver(clock);
    const auto gga = nmeaSentence("GNGGA,123519,4807.038,N,01131.000,E,4,00,0.9,0.0,M,,M,,");
    const auto gst = nmeaSentence("GNGST,123519,0,0,0,0,0.3,0.4,0.6");
    receiver.feed(gst);
    QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
    for (const char byte : gga) {
        receiver.feed(std::string_view(&byte, 1));
    }
    const auto fixes = receiver.reports<GPSDecodedPosition>();
    QCOMPARE(fixes.size(), 1);
    QCOMPARE(fixes[0].navigation.fixType, GPSPositionReport::FixType::RTKFixed);
    QVERIFY(std::abs(fixes[0].navigation.latitudeDegrees - 48.1173) < 1e-8);
    QCOMPARE(fixes[0].navigation.altitudeMslMeters, 0);
    QVERIFY(std::isnan(fixes[0].navigation.altitudeEllipsoidMeters));
    QVERIFY(std::abs(fixes[0].navigation.horizontalAccuracyMeters - 0.5) < 1e-6);
    QCOMPARE(receiver.reports<GPSDecodedSatelliteUsage>().back().usedCount, 0);
    receiver.events.clear();
    receiver.clock.advanceBy(1000000);
    receiver.feed(nmeaSentence("GNGGA,123520,4807.038,N,01131.000,E,1,,0.9,1.0,M,2.0,M,,"));
    QVERIFY(std::isnan(receiver.reports<GPSDecodedPosition>().back().navigation.horizontalAccuracyMeters));
    QVERIFY(!receiver.reports<GPSDecodedSatelliteUsage>().back().usedCount);
    const auto positionTime = receiver.position.navigation.timestampUs;
    receiver.clock.advanceBy(1000);
    receiver.feed(nmeaSentence("GNGST,123520,0,0,0,0,0.6,0.8,1.0"));
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QCOMPARE(receiver.position.navigation.timestampUs, positionTime);
    QVERIFY(std::isnan(receiver.position.navigation.horizontalAccuracyMeters));
    receiver.events.clear();
    auto corrupt = gga;
    corrupt[10] ^= 1;
    receiver.feed(corrupt);
    receiver.feed(gga.substr(0, 8) + "\r" + gga.substr(8));
    QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
    receiver.feed(nmeaSentence("GNGGA,123521,,,,,0,00,0.9,,M,,M,,"));
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QCOMPARE(receiver.position.navigation.fixType, GPSPositionReport::FixType::NoFix);
    QVERIFY(std::isnan(receiver.position.navigation.latitudeDegrees) && std::isnan(receiver.position.navigation.longitudeDegrees));
    QCOMPARE(receiver.reports<GPSDecodedSatelliteUsage>().back().usedCount, 0);
    receiver.events.clear();
    const auto recovery = nmeaSentence("GNGGA,123522,4807.038,N,01131.000,E,4,00,0.9,0.0,M,,M,,");
    receiver.feed(std::string(10000, 'A') + "\n" + recovery);
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QVERIFY(receiver.reports<GPSSurveyReport>().empty());
    QVERIFY(receiver.writes == 0 && receiver.reads == 0 && receiver.baud == 0);

    for (const auto* body : {"GNRMC,123522,V,,,,,,,090926,,,N", "GNGLL,,,,,123522,V", "GPGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6"}) {
        receiver.feed(recovery);
        receiver.events.clear();
        receiver.feed(nmeaSentence(body));
        const auto invalid = receiver.reports<GPSDecodedPosition>();
        QVERIFY(invalid.size() == 1 && invalid.front().navigation.fixType == GPSPositionReport::FixType::NoFix);
        QVERIFY(std::isnan(invalid.front().navigation.latitudeDegrees) && std::isnan(invalid.front().navigation.horizontalAccuracyMeters));
    }
}

void corrections(GPSTestClock& clock)
{
    const auto text = nmeaSentence("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
    std::vector<uint8_t> payload{0x3e, 0xd0};
    payload.insert(payload.end(), text.begin(), text.end());
    const auto binary = rtcmPacket(payload);
    for (size_t split = 0; split <= binary.size(); ++split) {
        Receiver receiver(clock);
        receiver.consume(std::span(binary).first(split));
        receiver.consume(std::span(binary).subspan(split));
        QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
        QCOMPARE(receiver.reports<GPSRTCMFrame>().size(), 1);
        const auto correction = receiver.reports<GPSRTCMFrame>().front();
        QCOMPARE(correction.bytes, QByteArray(reinterpret_cast<const char*>(binary.data()), static_cast<qsizetype>(binary.size())));
        QVERIFY(receiver.writes == 0 && receiver.reads == 0);
    }
    Receiver receiver(clock);
    auto corrupt = binary;
    QVERIFY(!corrupt.empty());
    corrupt.back() ^= 1;
    receiver.consume(corrupt);
    QVERIFY(receiver.reports<GPSRTCMFrame>().empty());
    receiver.feed(text);
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);

    const auto inner = rtcmPacket(std::array<uint8_t, 2>{0x3e, 0xd0});
    payload.clear();
    for (int index = 0; index < 30; ++index) {
        payload.insert(payload.end(), inner.begin(), inner.end());
    }
    auto outer = rtcmPacket(payload);
    outer.back() ^= 1;
    receiver.events.clear();
    receiver.consume(outer);
    for (int index = 0; index < 30; ++index) {
        receiver.consume({});
    }
    QCOMPARE(receiver.reports<GPSRTCMFrame>().size(), 30);
}

void satellites(GPSTestClock& clock)
{
    Receiver receiver(clock);
    receiver.feed(nmeaSentence("GPGSV,2,1,05,01,10,20,30,02,20,30,40,03,30,40,50,04,40,50,60"));
    QVERIFY(receiver.reports<GPSDecodedSatellites>().empty());
    receiver.feed(nmeaSentence("GPGSV,2,2,05,05,50,60,70"));
    QVERIFY(receiver.reports<GPSDecodedSatellites>().empty());
    receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    receiver.consume({});
    const auto reports = receiver.reports<GPSDecodedSatellites>();
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports[0].constellations.size(), 2);
    QCOMPARE(reports[0].constellations[0].constellation, GPSConstellation::GPS);
    QCOMPARE(reports[0].constellations[0].inView, 5);
    QCOMPARE(reports[0].constellations[1].constellation, GPSConstellation::SBAS);
    QCOMPARE(reports[0].constellations[1].inView, 0);
    QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
    QCOMPARE(receiver.writes, 0);
}

void gnsSatelliteBoundary(GPSTestClock& clock)
{
    Receiver receiver(clock);
    const auto send = [&](const char* body) { receiver.feed(nmeaSentence(body)); };
    send("GNGNS,123519,4807.038,N,01131.000,E,NDD,11,1.3,168.9,-39.5,,,V");
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::Differential);
    QCOMPARE(receiver.position.navigation.altitudeEllipsoidMeters, 129.4);
    send("GLGSA,A,3,65,,,,,,,,,,,,1.0,0.8,0.6");
    send("GLGSV,1,1,01,65,40,083,46");
    // A per-system supplement with no mode cannot advance the epoch or declare a loss.
    send("GPGNS,123520,,,,,,7,,,,5.2,23");
    QVERIFY(receiver.reports<GPSDecodedSatellites>().empty());
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    send("GNGNS,123520,4807.038,N,01131.000,E,NDD,11,1.3,168.9,-39.5,,,V");
    const auto reports = receiver.reports<GPSDecodedSatellites>();
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports.front().constellations.size(), 1);
    QCOMPARE(reports.front().constellations.front().inView, 1);
    QCOMPARE(reports.front().constellations.front().inUse, 1);
}

void satelliteEpochBoundaries(GPSTestClock& clock)
{
    Receiver receiver(clock);
    const auto send = [&](const char* body) { receiver.feed(nmeaSentence(body)); };
    send("GPGSV,2,1,05,01,10,20,30,02,20,30,40,03,30,40,50,04,40,50,60,1");
    send("GLGSV,1,1,01,65,10,20,30,1");
    send("GPGSV,2,2,05,05,50,60,70,1");
    send("GPGSV,1,1,01,07,10,20,45,7");
    QVERIFY(receiver.reports<GPSDecodedSatellites>().empty());
    send("GNRMC,120001.00,V,,,,,,,090926,,,N");
    auto reports = receiver.reports<GPSDecodedSatellites>();
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports[0].constellations.size(), 3);
    QVERIFY(reports[0].constellations[0].constellation == GPSConstellation::GPS && reports[0].constellations[0].inView == 6);
    QVERIFY(reports[0].constellations[1].constellation == GPSConstellation::GLONASS && reports[0].constellations[1].inView == 1);
    QCOMPARE(reports[0].constellations[0].inViewTimestampUs, 1000000);
    receiver.events.clear();
    receiver.feed(nmeaSentence("GPGSA,A,3,01,,,,,,,,,,,,1.0,0.8,0.6"));
    receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    receiver.consume({});
    reports = receiver.reports<GPSDecodedSatellites>();
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports[0].constellations.size(), 2);
    QCOMPARE(reports[0].constellations[0].inViewTimestampUs, 0);
    QCOMPARE(reports[0].constellations[0].inUse, 1);
    QCOMPARE(reports[0].constellations[1].inUse, 0);

    receiver.events.clear();
    send("GPGSV,2,1,05,01,10,20,30,02,20,30,40,03,30,40,50,04,40,50,60");
    send("GLGSV,1,1,01,66,10,20,30");
    receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    receiver.consume({});
    reports = receiver.reports<GPSDecodedSatellites>();
    QVERIFY(reports.size() == 1 && reports[0].constellations[0].constellation == GPSConstellation::GLONASS);
    receiver.events.clear();
    send("GPGSV,2,2,05,05,50,60,70");
    receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    receiver.consume({});
    QVERIFY(receiver.events.empty());
    send("GPGSV,1,1,00");
    receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
    receiver.consume({});
    reports = receiver.reports<GPSDecodedSatellites>();
    QVERIFY(reports.size() == 1 && reports[0].constellations.size() == 2 && reports[0].constellations[0].inView == 0);
}

void satelliteSignals(GPSTestClock& clock)
{
    Receiver receiver(clock);
    GPSDecodedData::SatelliteCounts counts;
    auto flush = [&]() {
        receiver.clock.advanceBy(NMEA::SatelliteAssembler::IDLE_TIMEOUT);
        receiver.consume({});
        const auto events = receiver.reports<GPSDecodedSatellites>();
        receiver.events.clear();
        return events.size() == 1 ? counts.update(events.front(), clock.nowUs()) : GPSSatelliteReport{};
    };

    receiver.feed(nmeaSentence("GPGSV,1,1,04,05,,,46,02,17,308,41,12,,,,18,91,001,100,1"));
    receiver.feed(nmeaSentence("GPGSV,1,1,03,02,17,308,44,05,40,083,38,25,07,360,22,6"));
    receiver.feed(nmeaSentence("GLGSV,1,1,01,65,50,361,40,1"));
    auto report = flush();
    using Use = GPSSatellite::Use;
    QCOMPARE(report.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 5, {}}, {GPSConstellation::GLONASS, 1, {}}}));
    // Signal and direction can come from different bands. An invalid or missing field leaves the satellite in view.
    QCOMPARE(report.satellites,
             (QList<GPSSatellite>{
                 {GPSConstellation::GPS, 2, 308, 17, true, 44},
                 {GPSConstellation::GPS, 5, 83, 40, true, 46},
                 {GPSConstellation::GPS, 12},
                 {GPSConstellation::GPS, 18},
                 {GPSConstellation::GPS, 25, 0, 7, true, 22},
                 {GPSConstellation::GLONASS, 1, 0, 0, false, 40},
             }));

    // A later GSA updates membership without refreshing the view or guessing usage for another constellation.
    const auto viewReceipt = report.timestampUs;
    receiver.feed(nmeaSentence("GPGSA,A,3,05,02,,,,,,,,,,,1.0,0.8,0.6"));
    report = flush();
    QCOMPARE(report.timestampUs, viewReceipt);
    QCOMPARE(report.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 5, 2}, {GPSConstellation::GLONASS, 1, {}}}));
    QCOMPARE(report.satellites.size(), 6);
    QCOMPARE(report.satellites[0].use, Use::Used);
    QCOMPARE(report.satellites[1].use, Use::Used);
    QCOMPARE(report.satellites[2].use, Use::Unused);
    QCOMPARE(report.satellites.last().use, Use::Unknown);

    const auto usageReceipt = clock.nowUs() - NMEA::SatelliteAssembler::IDLE_TIMEOUT.count();
    receiver.feed(nmeaSentence("GPGSV,1,1,01,05,30,024,37"));
    report = flush();
    QCOMPARE(report.satellites.size(), 2);
    QCOMPARE(report.satellites.first().use, Use::Used);
    constexpr auto timeout = std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count();
    const auto expired = counts.expire(usageReceipt + timeout);
    QVERIFY(expired);
    QCOMPARE(expired->satellites.size(), 1);
    QCOMPARE(expired->satellites.first().use, Use::Unknown);
    QVERIFY(!expired->constellations.first().used);
    const auto empty = counts.expire(report.timestampUs + timeout);
    QVERIFY(empty);
    QVERIFY(empty->satellites.isEmpty());
    QVERIFY(empty->constellations.isEmpty());
}

void satelliteBatchDeadline(GPSTestClock& clock)
{
    Receiver receiver(clock);
    receiver.feed(nmeaSentence("GLGSV,1,1,01,65,10,20,30"));
    for (int page = 1; page <= 10; ++page) {
        receiver.feed(nmeaSentence("GPGSV,64," + std::to_string(page) + ",256,01,10,20,30,02,20,30,40,03,30,40,50,04,40,50,60"));
        receiver.clock.advanceBy(100000);
    }
    QVERIFY(receiver.reports<GPSDecodedSatellites>().empty());
    receiver.consume({});
    const auto reports = receiver.reports<GPSDecodedSatellites>();
    QCOMPARE(reports.size(), 1);
    QCOMPARE(reports[0].constellations[0].constellation, GPSConstellation::GLONASS);
    QCOMPARE(reports[0].constellations[0].inViewTimestampUs, 1000000);
}

/// A NAV-PVT 3D fix at 47 N 8 E, ended by NAV-EOE.

void protocolSwitch(GPSTestClock& clock)
{
    Receiver receiver(clock);
    receiver.feed(nmeaSentence("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
    receiver.consume(ubxNavigationEpoch(ubxFix3D(), 1000));
    // NMEA, recognised first, supplies the positions while it delivers them.
    QCOMPARE(receiver.inputs(), std::vector<GPSType>{GPSType::passive});
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QVERIFY(std::isnan(receiver.position.navigation.horizontalAccuracyMeters));
    receiver.events.clear();
    receiver.clock.advanceBy(std::chrono::microseconds(Passive::SOURCE_TIMEOUT).count() - 1);
    receiver.consume(ubxNavigationEpoch(ubxFix3D(), 2000));
    QVERIFY(receiver.events.empty());
    // Silent for three seconds, it gives way to UBX, whose positions then win.
    receiver.clock.advanceBy(1);
    receiver.consume(ubxNavigationEpoch(ubxFix3D(), 3000));
    QCOMPARE(receiver.inputs(), std::vector<GPSType>{GPSType::ublox});
    QCOMPARE(receiver.reports<GPSDecodedPosition>().size(), 1);
    QCOMPARE(receiver.position.navigation.horizontalAccuracyMeters, 0.0f);
    receiver.events.clear();
    receiver.feed(nmeaSentence("GPGGA,123523,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
    QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
    QCOMPARE(receiver.writes, 0);
}

/// The oracles serialized these fixtures; synthetic_fixtures.py names the cases.
void heading(GPSTestClock& clock)
{
    struct Expected
    {
        const char* file;
        std::vector<double> degrees;
        std::vector<double> accuracies;
    };

    constexpr double NONE = std::numeric_limits<double>::quiet_NaN();
    const Expected fixtures[] = {
        {"synthetic-heading.nmea", {123.45, NONE, 234.56, 234.56, NONE, NONE, NONE}, {NONE, NONE, NONE, NONE, NONE, NONE, NONE}},
        {"synthetic-heading.ubx", {123.45677, NONE, NONE, NONE, NONE}, {0.43209, NONE, NONE, NONE, NONE}},
        {"synthetic-heading.sbf", {270, 270, 270, NONE, NONE, 270}, {NONE, 1.5, NONE, NONE, NONE, NONE}},
    };
    for (const auto& expected : fixtures) {
        Receiver receiver(clock);
        const auto bytes = fixtureBytes(expected.file);
        QVERIFY(bytes);
        receiver.consume(*bytes);
        const auto headings = receiver.reports<GPSHeadingReport>();
        QCOMPARE(headings.size(), expected.degrees.size());
        for (size_t index = 0; index < headings.size(); ++index) {
            QVERIFY2(matches(headings[index].degrees, expected.degrees[index]), expected.file);
            QVERIFY2(matches(headings[index].accuracyDegrees, expected.accuracies[index]), expected.file);
        }
        QVERIFY(receiver.reports<GPSDecodedPosition>().empty());
        QCOMPARE(receiver.writes, 0);
    }

    // Unicore's own log, of a baseline with fixed ambiguities, a float one and none.
    Receiver unicore(clock);
    const auto logged = [&unicore](const char* solution) {
        unicore.events.clear();
        unicore.feed(unicoreNative("UNIHEADINGA", std::string(solution) + ",2.7889,296.7233,-25.7710,0.0000,0.1127,0.1812,\"999\",49,37,37,0,3,00,1,51"));
        return unicore.reports<GPSHeadingReport>();
    };
    const auto fixed = logged("SOL_COMPUTED,L1_INT");
    QCOMPARE(fixed.size(), 1);
    QCOMPARE(fixed[0].degrees, 296.7233);
    QCOMPARE(fixed[0].accuracyDegrees, 0.1127);
    QCOMPARE(unicore.inputs(), std::vector<GPSType>{GPSType::passive});
    for (const char* solution : {"SOL_COMPUTED,NARROW_FLOAT", "INSUFFICIENT_OBS,NONE", "INSUFFICIENT_OBS,L1_INT"}) {
        const auto lost = logged(solution);
        QVERIFY2(lost.size() == 1 && std::isnan(lost[0].degrees), solution);
    }

    // A malformed sentence says nothing about the heading.
    Receiver receiver(clock);
    for (const auto* body : {"GNHDT,360.1,T", "GNHDT,-1,T", "GNHDT,x,T", "GNHDT", "GNTHS,90"}) {
        receiver.feed(nmeaSentence(body));
    }
    QVERIFY(receiver.reports<GPSHeadingReport>().empty());
}

void correctionAge(GPSTestClock& clock)
{
    using Age = std::optional<GPSCorrectionAge>;
    const std::pair<const char*, std::vector<Age>> fixtures[] = {
        {"synthetic-correction-age.ubx",
         {std::nullopt, GPSCorrectionAge{0, 1}, GPSCorrectionAge{2, 5}, GPSCorrectionAge{90, 120}, GPSCorrectionAge{120, std::numeric_limits<double>::infinity()}}},
        {"synthetic-correction-age.sbf", {std::nullopt, GPSCorrectionAge::exactly(0), GPSCorrectionAge::exactly(1.23)}},
        {"synthetic-correction-age.nmea", {std::nullopt, GPSCorrectionAge::exactly(1.2), std::nullopt}},
    };
    for (const auto& [file, expected] : fixtures) {
        Receiver receiver(clock);
        const auto bytes = fixtureBytes(file);
        QVERIFY(bytes);
        receiver.consume(*bytes);
        std::vector<Age> ages;
        for (const auto& fix : receiver.reports<GPSDecodedPosition>()) {
            ages.push_back(fix.navigation.correctionAge);
        }
        QVERIFY2(ages == expected, file);
    }
}

/// A u-blox base reports its held position as an ordinary fix in NMEA; only its UBX output tells them apart.
void heldPosition(GPSTestClock& clock)
{
    Receiver receiver(clock);
    auto timeOnly = ubxFix3D();
    timeOnly[20] = 5;
    const auto fixAfter = [&](const char* quality) {
        receiver.clock.advanceBy(1s);
        receiver.feed(nmeaSentence(std::string("GPGGA,,4807.038,N,01131.000,E,") + quality + ",08,0.9,545.4,M,46.9,M,,"));
        return receiver.position.navigation.fixType;
    };
    QCOMPARE(fixAfter("1"), GPSFixQuality::Fix3D);
    receiver.consume(ubxNavigationEpoch(timeOnly, 1000));
    QCOMPARE(fixAfter("1"), GPSFixQuality::Static);
    QVERIFY(std::abs(receiver.position.navigation.latitudeDegrees - 48.1173) < 1e-8);
    QCOMPARE(receiver.inputs(), std::vector<GPSType>{GPSType::passive});
    // Losing the position is still reported.
    QCOMPARE(fixAfter("0"), GPSFixQuality::NoFix);
    receiver.feed(nmeaSentence("GPRMC,123519,A,4807.038,N,01131.000,E,2.0,90.0,230394,,,A"));
    receiver.feed(nmeaSentence("GPGSA,A,2,01,02,03,,,,,,,,,,1.0,0.8,0.6"));
    receiver.feed(nmeaSentence("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::Static);
    // Set up as a rover again, or its UBX output turned off, the receiver measures its position.
    receiver.consume(ubxNavigationEpoch(ubxFix3D(), 4000));
    QCOMPARE(fixAfter("1"), GPSFixQuality::Fix3D);
    receiver.consume(ubxNavigationEpoch(timeOnly, 5000));
    QCOMPARE(fixAfter("1"), GPSFixQuality::Static);
    receiver.clock.advanceBy(Passive::SOURCE_TIMEOUT);
    QCOMPARE(fixAfter("1"), GPSFixQuality::Fix3D);
}

/// Without a rate, the receiver's is found by listening at each usual rate for 2.2 s, and nothing is written.
void listensForRate(GPSTestClock& clock)
{
    const QByteArray gga = nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");

    const struct
    {
        unsigned rate;
        QByteArray stream;
        std::vector<GPSType> inputs;
    } receivers[] = {
        {115200, gga, {GPSType::passive}},
        {9600, gga, {GPSType::passive}},
        {38400, toByteArray(ubxNavigationEpoch(ubxFix3D(), 1000)), {GPSType::ublox}},
        {230400, SBFReceiverModel::pvt(12, 1000), {GPSType::septentrio}},
        // A receiver that only sends corrections has no protocol to name.
        {921600, toByteArray(rtcmPacket(std::array<uint8_t, 2>{0x3e, 0xd0})), {}},
    };

    for (const auto& sent : receivers) {
        const GPSProtocolLogCapture log;
        ListenedReceiver receiver(clock, sent.rate, sent.stream);
        QCOMPARE(receiver.listen(), sent.rate);
        QVERIFY(receiver.runtime.receiverReady());
        const auto found = std::ranges::find(LISTEN_RATES, sent.rate);
        QVERIFY(found != LISTEN_RATES.end());
        QCOMPARE(receiver.rates, std::vector<unsigned>(LISTEN_RATES.begin(), found + 1));
        // A window for each rate that only carried noise, and the read that delivered the stream.
        QCOMPARE(receiver.elapsed, (found - LISTEN_RATES.begin()) * Passive::LISTEN_WINDOW + ListenedReceiver::READ_INTERVAL);
        QVERIFY(receiver.elapsed <= Passive::LISTEN_BUDGET);
        QCOMPARE(receiver.runtime.identity(), QStringLiteral("Found at %1 baud").arg(sent.rate));
        QCOMPARE(inputProtocols(receiver), sent.inputs);
        QCOMPARE(receiver.writes, 0);
        QVERIFY2(log.warnings().isEmpty(), qPrintable(log.warnings().join(u'\n')));
    }
}

void preferredRate(GPSTestClock& clock)
{
    for (const auto& [preferred, expected] : {
             std::pair{38400u, std::vector<unsigned>{38400}},
             std::pair{9600u, std::vector<unsigned>{9600, 115200, 38400}},
             std::pair{12345u, std::vector<unsigned>{115200, 9600, 38400}},
         }) {
        ListenedReceiver receiver(clock, 38400, nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
        QCOMPARE(receiver.listen(preferred), 38400u);
        QCOMPARE(receiver.rates, expected);
        QCOMPARE(receiver.writes, 0);
    }
}

/// Listening ends without a rate when nothing a passive input reads arrives at any, when the link runs at none, and
/// when the link fails.
void listensInVain(GPSTestClock& clock)
{
    const GPSProtocolLogCapture log;
    {
        // A device that is no GNSS receiver, or one that sends at a rate that is not listened at.
        ListenedReceiver receiver(clock, 1200, nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,"));
        QCOMPARE(receiver.listen(), 0U);
        QVERIFY(!receiver.runtime.receiverReady());
        QCOMPARE(receiver.runtime.error(), GPSProtocolError::Protocol);
        QCOMPARE(receiver.runtime.errorDetail(),
                 QStringLiteral("No NMEA, UBX, SBF or RTCM output arrived at 115200, 9600, 38400, 4800, 57600, 19200, "
                                "230400, 460800, 921600 baud. Select the receiver's baud rate if it reports less often "
                                "than every two seconds"));
        QCOMPARE(receiver.rates, LISTEN_RATES);
        QCOMPARE(receiver.elapsed, Passive::LISTEN_BUDGET);
        QVERIFY(receiver.runtime.identity().isEmpty());
        QVERIFY(receiver.events.empty());
        QCOMPARE(receiver.writes, 0);
    }
    {
        // A silent link takes as long, and a rate the link refuses is left out.
        ListenedReceiver receiver(clock, 0, {});
        receiver.noise.clear();
        receiver.unsupported = {115200, 4800, 921600};
        QCOMPARE(receiver.listen(), 0U);
        QCOMPARE(receiver.rates, (std::vector<unsigned>{9600, 38400, 57600, 19200, 230400, 460800}));
        QVERIFY2(receiver.runtime.errorDetail().contains(QStringLiteral("arrived at 9600, 38400, 57600, 19200, 230400, 460800 baud.")), qPrintable(receiver.runtime.errorDetail()));
        QCOMPARE(receiver.elapsed, 6 * Passive::LISTEN_WINDOW);
    }
    {
        ListenedReceiver receiver(clock, 0, {});
        receiver.unsupported = LISTEN_RATES;
        QCOMPARE(receiver.listen(), 0U);
        QCOMPARE(receiver.runtime.errorDetail(), QStringLiteral("The link cannot run at any of the supported baud rates"));
        QCOMPARE(receiver.elapsed, std::chrono::milliseconds::zero());
    }
    {
        ListenedReceiver receiver(clock, 0, {});
        receiver.failure = GPSReadStatus::Cancelled;
        QCOMPARE(receiver.listen(), 0U);
        QCOMPARE(receiver.runtime.error(), GPSProtocolError::Cancelled);
        QCOMPARE(receiver.rates, std::vector<unsigned>{115200});
        QCOMPARE(receiver.writes, 0);
    }
}

constexpr GPSTest::ProtocolScenario SCENARIOS[] = {
    {"configuration", configuration},
    {"listens-for-rate", listensForRate},
    {"preferred-rate", preferredRate},
    {"listens-in-vain", listensInVain},
    {"navigation", navigation},
    {"corrections", corrections},
    {"satellites", satellites},
    {"satellite-signals", satelliteSignals},
    {"satellite-epoch-boundaries", satelliteEpochBoundaries},
    {"gns-satellite-boundary", gnsSatelliteBoundary},
    {"satellite-batch-deadline", satelliteBatchDeadline},
    {"protocol-switch", protocolSwitch},
    {"held-position", heldPosition},
    {"heading", heading},
    {"correction-age", correctionAge},
};

}  // namespace

void PassiveProtocolTest::_scenario_data()
{
    addScenarioRows(SCENARIOS);
}

void PassiveProtocolTest::_scenario()
{
    runScenario(SCENARIOS);
}

UT_REGISTER_TEST_LIGHTWEIGHT(PassiveProtocolTest)
