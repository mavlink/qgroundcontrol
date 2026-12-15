#include "GPSNMEAStreamTest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QList>
#include <QtCore/QStringList>

#include "GPSNMEAStream.h"
#include "GPSObservation.h"
#include "GPSProtocolRuntime.h"
#include "NMEASentence.h"
#include "Protocols/Support/GPSEventSummary.h"
#include "Protocols/Support/GPSProtocolTestData.h"
#include "Protocols/Support/GPSTestClock.h"
#include "Protocols/Support/ProtocolTestPackets.h"

using namespace GPSTest;

namespace {

/// Standard NMEA through the runtime: the composition an ASCII family without vendor sentences uses.
class NMEAStreamFamily final : public GPSFamilyProtocol
{
public:
    bool configure(GPSCommandChannel&, GPSConfig, unsigned&) override { return true; }

    GPSReceiveUpdates onFrame(const GPSFrame& frame, GPSDecodeContext& context) override { return _nmea.onFrame(frame, context); }

    void flush(GPSDecodeContext& context) override { _nmea.flush(context); }

private:
    GPSNMEAStream _nmea;
};

constexpr GPSReceiverFamily NMEA_FAMILY{.type = GPSType::passive, .stream = GPSNMEAStream::STREAM};

QByteArray rtcm(uint16_t message, int size)
{
    std::vector<uint8_t> payload(static_cast<size_t>(size), 0x5a);
    payload[0] = static_cast<uint8_t>(message >> 4);
    payload[1] = static_cast<uint8_t>(message << 4);
    return toByteArray(rtcmPacket(payload));
}

/// Dense multi-constellation epochs with interleaved RTCM3.
QByteArray syntheticEpochs()
{
    QByteArray stream;
    for (int second = 0; second < 6; ++second) {
        const std::string utc = "12000" + std::to_string(second) + ".00";
        stream += nmeaBytes("GPGGA," + utc + ",4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
        stream += nmeaBytes("GNGNS," + utc + ",4807.038,N,01131.000,E,AANN,12,0.9,545.4,46.9,,");
        stream += rtcm(1005, 19);
        stream += nmeaBytes("GNGSA,A,3,01,02,03,04,,,,,,,,,1.8,0.9,1.5,1");
        stream += nmeaBytes("GNGSA,A,3,65,66,,,,,,,,,,,1.8,0.9,1.5,2");
        stream += nmeaBytes("GPGSV,2,1,05,01,40,083,46,02,17,308,41,03,07,344,39,04,22,228,45");
        stream += rtcm(1077, 60) + rtcm(1087, 40);
        stream += nmeaBytes("GPGSV,2,2,05,05,11,111,40");
        stream += nmeaBytes("GLGSV,1,1,02,65,22,100,40,66,33,200,41");
        stream += nmeaBytes("GAGSV,1,1,01,11,22,100,40");
        stream += nmeaBytes("GBGSV,1,1,01,21,22,100,40");
        stream += nmeaBytes("GQGSV,1,1,01,193,22,100,40");
        stream += rtcm(1097, 30) + rtcm(1127, 30) + rtcm(1230, 8);
        stream += nmeaBytes("GPGST," + utc + ",0.5,0.3,0.2,45.0,0.3,0.4,0.6");
        stream += nmeaBytes("GPZDA," + utc + ",12,07,2026,00,00");
        stream += "#UNKNOWN,1,2;3*00\r\n";
        stream += QByteArray("\x01\x02garbage\r\n", 11);
        stream += nmeaBytes("GPGGA," + utc + ",4807.038,N,01131.000,E,0,00,,,M,,M,,");
    }
    return stream;
}

/// The events of @a bytes decoded in @a chunk sized pieces, one summary line per event; batch boundaries are dropped.
QStringList decodeEvents(const QByteArray& bytes, qsizetype chunk)
{
    QStringList events;
    GPSRuntimeObserver observer;
    observer.decoded = [&events](const GPSEventBatch& batch) { events += summary(batch).mid(1); };
    GPSProtocolRuntime runtime(NMEA_FAMILY, std::make_unique<NMEAStreamFamily>(), {.clock = {.nowUs = [] { return GPSTestClock::START_US; }}}, std::move(observer));
    const auto* data = reinterpret_cast<const uint8_t*>(bytes.constData());
    for (qsizetype offset = 0; offset < bytes.size(); offset += chunk) {
        (void) runtime.consume({data + offset, static_cast<size_t>(std::min(chunk, bytes.size() - offset))});
    }
    (void) runtime.consume({});
    return events;
}

/// Standard NMEA sentences on a controllable clock, keeping the latest published position.
struct NMEAReceiver
{
    NMEAReceiver()
        : runtime(NMEA_FAMILY, std::make_unique<NMEAStreamFamily>(), {.clock = {.nowUs = [this] { return now; }}}, {.decoded = [this](const GPSEventBatch& batch) {
                      for (const auto& event : batch.events) {
                          if (const auto* report = std::get_if<GPSDecodedPosition>(&event)) {
                              receipts.append(report->navigation.timestampUs);
                              published = *report;
                          }
                      }
                  }})
    {}

    void feed(const QByteArray& body) { send(QByteArray::fromStdString(nmeaSentence({body.constData(), static_cast<size_t>(body.size())}))); }

    void send(const QByteArray& bytes) { (void) runtime.consume({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())}); }

    uint64_t now = 1000000;
    QList<uint64_t> receipts;
    std::optional<GPSDecodedPosition> published;
    GPSProtocolRuntime runtime;
};

QByteArray gga(const QByteArray& utc)
{
    return "GPGGA," + utc + ",4807.038,N,01131.000,E,1,08,0.9,100.0,M,10.0,M,,";
}

QByteArray gns(const QByteArray& utc)
{
    return "GNGNS," + utc + ",4807.038,N,01131.000,E,NAAN,14,0.9,100.0,10.0,,,V";
}

constexpr auto GSA = "GPGSA,A,3,01,,,,,,,,,,,,1.0,0.8,0.6";

QByteArray rmc(const QByteArray& utc)
{
    return "GPRMC," + utc + ",A,4807.038,N,01131.000,E,2.0,90.0,230394,,,A";
}

QByteArray gst(const QByteArray& utc)
{
    return "GPGST," + utc + ",0,0,0,0,0.3,0.4,0.6";
}

constexpr qsizetype PRODUCTIVE_INPUTS = 5;

}  // namespace

void GPSNMEAStreamTest::_chunkingIndependence_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<int>("chunk");

    QList<std::pair<QString, QByteArray>> inputs;
    const QDir corpus(QString::fromUtf8(GPSTest::CORPUS_DIR));
    for (const auto& name : corpus.entryList({QStringLiteral("*.nmea"), QStringLiteral("*.ascii")}, QDir::Files)) {
        inputs.append({name, readFile(corpus.filePath(name)).value_or(QByteArray())});
    }
    const QDir fixtures(QString::fromUtf8(GPSTest::FIXTURE_DIR));
    for (const auto& name : {QStringLiteral("gga.nmea"), QStringLiteral("synthetic-gga.nmea"), QStringLiteral("synthetic-gst.nmea"), QStringLiteral("mixed.gps")}) {
        inputs.append({QStringLiteral("fixture-") + name, readFile(fixtures.filePath(name)).value_or(QByteArray())});
    }
    inputs.append({QStringLiteral("synthetic-epochs"), syntheticEpochs()});
    QVERIFY(inputs.size() > 12);
    // Inputs without a standard navigation epoch decode to nothing; the navigation inputs must produce events.
    const auto productive = std::count_if(inputs.cbegin(), inputs.cend(), [](const auto& input) { return !decodeEvents(input.second, input.second.size()).isEmpty(); });
    QVERIFY2(productive >= PRODUCTIVE_INPUTS, qPrintable(QString::number(productive)));
    for (const auto& [name, bytes] : inputs) {
        QVERIFY2(!bytes.isEmpty(), qPrintable(name));
        for (const int chunk : {1, 7, 150}) {
            QTest::addRow("%s-%d", qPrintable(name), chunk) << bytes << chunk;
        }
    }
}

void GPSNMEAStreamTest::_chunkingIndependence()
{
    QFETCH(QByteArray, bytes);
    QFETCH(int, chunk);
    QCOMPARE(decodeEvents(bytes, chunk), decodeEvents(bytes, bytes.size()));
}

void GPSNMEAStreamTest::_limitsReceiveToSatelliteDeadline()
{
    GPSTestClock clock(GPSTestClock::START_US);

    class Probe final : public GPSFamilyProtocol
    {
    public:
        bool configure(GPSCommandChannel&, GPSConfig, unsigned&) override { return true; }

        GPSReceiveUpdates onFrame(const GPSFrame& frame, GPSDecodeContext& context) override { return nmea.onFrame(frame, context); }

        GPSNMEAStream nmea;
    };

    auto probe = std::make_unique<Probe>();
    auto& nmea = probe->nmea;
    GPSProtocolRuntime runtime(NMEA_FAMILY, std::move(probe), {.clock = {.nowUs = [&clock] { return clock.nowUs(); }}});
    QCOMPARE(nmea.limitReceiveTimeout(std::chrono::milliseconds(5000), clock.nowUs()), std::chrono::milliseconds(5000));
    const QByteArray partial = nmeaBytes("GPGSV,2,1,05,01,40,083,46,02,17,308,41,03,07,344,39,04,22,228,45");
    (void) runtime.consume({reinterpret_cast<const uint8_t*>(partial.constData()), static_cast<size_t>(partial.size())});
    // An incomplete multipart view is published once idle, so a receive may not block past that.
    const auto limited = nmea.limitReceiveTimeout(std::chrono::milliseconds(5000), clock.nowUs());
    QVERIFY(limited > std::chrono::milliseconds::zero());
    QVERIFY(limited <= NMEA::SatelliteAssembler::BATCH_TIMEOUT);
}

void GPSNMEAStreamTest::_vdopEpoch_data()
{
    QTest::addColumn<QByteArray>("firstUtc");
    QTest::addColumn<QByteArray>("nextUtc");
    QTest::addColumn<quint64>("elapsedUs");
    QTest::newRow("same-time") << QByteArray("123519") << QByteArray("123519") << quint64(1000);
    QTest::newRow("next-epoch") << QByteArray("123519") << QByteArray("123520") << quint64(1000000);
    QTest::newRow("midnight") << QByteArray("235959") << QByteArray("000000") << quint64(1000000);
    QTest::newRow("clock-stopped") << QByteArray("123519") << QByteArray("123519") << quint64(7000000);
    QTest::newRow("missing-epoch") << QByteArray("123519") << QByteArray() << quint64(1000);
}

void GPSNMEAStreamTest::_vdopEpoch()
{
    QFETCH(QByteArray, firstUtc);
    QFETCH(QByteArray, nextUtc);
    QFETCH(quint64, elapsedUs);
    NMEAReceiver receiver;
    receiver.feed(rmc(firstUtc));
    receiver.feed(GSA);
    receiver.feed(gst(firstUtc));
    QVERIFY(!receiver.published);
    receiver.feed(gga(firstUtc));
    QVERIFY(receiver.published);
    QCOMPARE(receiver.published->navigation.horizontalAccuracyMeters, 0.5f);
    QCOMPARE(receiver.published->navigation.verticalDop, 0.6f);
    receiver.now += elapsedUs;
    receiver.feed(gga(nextUtc));
    QCOMPARE(receiver.receipts.size(), 2);
    QCOMPARE(receiver.published->navigation.timestampUs, receiver.now);
    QCOMPARE(receiver.published->navigation.horizontalDop, 0.9f);
    QVERIFY(std::isnan(receiver.published->navigation.verticalDop));
    QVERIFY(std::isnan(receiver.published->navigation.horizontalAccuracyMeters));
    QVERIFY(!receiver.published->velocityValid);
}

void GPSNMEAStreamTest::_gsaHdopFallback()
{
    NMEAReceiver receiver;
    receiver.feed(rmc("123519"));
    receiver.feed(GSA);
    receiver.feed(gga("123519").replace(",0.9,", ",,"));
    QVERIFY(receiver.published);
    const auto& navigation = receiver.published->navigation;
    QCOMPARE(navigation.horizontalDop, 0.8f);
    QVERIFY(GPSObservation::fromNavigation(navigation, receiver.now).usable());

    receiver.feed(rmc("123520"));
    receiver.feed(GSA);
    receiver.feed(gga("123520"));
    QCOMPARE(receiver.published->navigation.horizontalDop, 0.9f);
}

void GPSNMEAStreamTest::_gnsEpoch_data()
{
    QTest::addColumn<bool>("ggaFirst");
    QTest::addColumn<bool>("ggaLast");
    QTest::newRow("gns-only") << false << false;
    QTest::newRow("gga-gns") << true << false;
    QTest::newRow("gns-gga") << false << true;
}

void GPSNMEAStreamTest::_gnsEpoch()
{
    QFETCH(bool, ggaFirst);
    QFETCH(bool, ggaLast);
    NMEAReceiver receiver;
    for (int i = 0; i < 4; ++i) {
        const auto utc = QByteArray::number(123500 + i);
        receiver.feed(gst(utc));
        receiver.feed(rmc(utc));
        const auto receipt = receiver.now;
        if (ggaFirst) {
            receiver.feed(gga(utc));
            receiver.feed(gga(utc).replace(0, 2, "GA"));
            receiver.now += 800000;
        }
        receiver.feed(gns(utc));
        receiver.feed("GPGNS," + utc + ",,,,,,7,,,,5.2,23");
        if (ggaLast) {
            receiver.feed(gga(utc));
        }
        QCOMPARE(receiver.receipts.size(), i + 1);
        const auto& navigation = receiver.published->navigation;
        QCOMPARE(navigation.timestampUs, receipt);
        QCOMPARE(navigation.fixType, GPSFixQuality::Fix3D);
        QCOMPARE(navigation.altitudeMslMeters, 100.0);
        QCOMPARE(navigation.altitudeEllipsoidMeters, 110.0);
        QCOMPARE(navigation.horizontalAccuracyMeters, 0.5f);
        QVERIFY(receiver.published->velocityValid);
        // After two consistent epochs the receiver waits for a combined count that follows a GPS-only count.
        QCOMPARE(navigation.satellitesUsed.value_or(0), ggaFirst && i < 2 ? 8 : 14);
        receiver.now = receipt + 1000000;
    }
    if (ggaFirst) {
        // An absent GNS must not hold the GGA past the next position, even when the order changes.
        receiver.feed(gga("123504"));
        QCOMPARE(receiver.receipts.size(), 4);
        receiver.now += 1000000;
        receiver.feed(gns("123505"));
        QCOMPARE(receiver.receipts.size(), 6);
        QCOMPARE(receiver.receipts.at(4), receiver.now - 1000000);
        QCOMPARE(receiver.receipts.last(), receiver.now);
        QCOMPARE(receiver.published->navigation.satellitesUsed, std::optional<uint8_t>(14));
    }
}

void GPSNMEAStreamTest::_gnsTalkers_data()
{
    QTest::addColumn<QByteArrayList>("burst");
    QTest::addColumn<int>("initialCount");
    const auto gps = QByteArray("GPGNS,123519,4807.038,N,01131.000,E,AN,05,0.9,100.0,10.0,,");
    const auto combined = gns("123519");
    const auto first = gga("123519");
    QTest::newRow("gps-combined") << QByteArrayList{gps, combined} << 5;
    QTest::newRow("combined-gps") << QByteArrayList{combined, gps} << 14;
    QTest::newRow("gga-gps-combined") << QByteArrayList{first, gps, combined} << 8;
    QTest::newRow("gga-combined-gps") << QByteArrayList{first, combined, gps} << 8;
}

void GPSNMEAStreamTest::_gnsTalkers()
{
    QFETCH(QByteArrayList, burst);
    QFETCH(int, initialCount);
    NMEAReceiver receiver;
    // A 5 Hz receiver can print the same whole second for each of these fixes.
    for (int i = 0; i < 5; ++i) {
        const auto receipt = receiver.now;
        for (const auto& body : burst) {
            receiver.feed(body);
            receiver.now += 10000;
        }
        QCOMPARE(receiver.receipts.size(), i + 1);
        QCOMPARE(receiver.receipts.last(), receipt);
        QCOMPARE(receiver.published->navigation.satellitesUsed.value_or(0), i < 2 ? initialCount : 14);
        receiver.now = receipt + 200000;
    }
}

void GPSNMEAStreamTest::_gnsScopedLoss_data()
{
    QTest::addColumn<QByteArray>("loss");
    QTest::newRow("system-id") << QByteArray("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,1");
    QTest::newRow("talker") << QByteArray("GPGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99");
}

void GPSNMEAStreamTest::_gnsScopedLoss()
{
    QFETCH(QByteArray, loss);
    NMEAReceiver receiver;
    const QByteArray fixed("GNGNS,123519,4807.038,N,01131.000,E,NFR,14,0.9,100.0,10.0,,");
    receiver.feed(loss);
    receiver.feed(rmc("123519").replace(0, 2, "GN"));
    receiver.feed(loss);
    receiver.feed(fixed);
    receiver.feed(loss);
    QCOMPARE(receiver.receipts.size(), 1);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::RTKFixed);
    QVERIFY(receiver.published->velocityValid);
    receiver.feed("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99");
    QCOMPARE(receiver.receipts.size(), 2);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::NoFix);
    QCOMPARE(receiver.published->navigation.satellitesUsed, std::optional<uint8_t>(0));
}

void GPSNMEAStreamTest::_malformedFixReports()
{
    NMEAReceiver receiver;
    receiver.feed(gga("123519"));
    receiver.feed(gns("246100"));
    receiver.feed(gga("bad"));
    receiver.feed("GNGNS,123520,,,,,NNN");
    receiver.feed("GNGNS,250000,,,,,NNN,00,,,,,");
    receiver.feed("GNGSA,A,1");
    receiver.feed("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,X");
    receiver.feed("GNGSA,A,1,9999,,,,,,,,,,,,99.99,99.99,99.99");
    QCOMPARE(receiver.receipts.size(), 1);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::Fix3D);
    receiver.feed("GNGNS,,,,,,NNN,00,,,,,");
    QCOMPARE(receiver.receipts.size(), 2);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::NoFix);
}

void GPSNMEAStreamTest::_gnsFixLoss()
{
    NMEAReceiver receiver;
    receiver.feed(gns("123519"));
    receiver.feed("GNGNS,123520,,,,,NNNN,00,,,,,");
    receiver.feed("GPGGA,123520,,,,,0,00,,,M,,M,,");
    receiver.feed("GNRMC,123520,V,,,,,,,230394,,,N");
    QCOMPARE(receiver.receipts.size(), 2);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::NoFix);
    QCOMPARE(receiver.published->navigation.satellitesUsed, std::optional<uint8_t>(0));
    QVERIFY(std::isnan(receiver.published->navigation.latitudeDegrees));
    receiver.feed(gns("123520"));
    QCOMPARE(receiver.receipts.size(), 3);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::Fix3D);
}

void GPSNMEAStreamTest::_lateNavigationFields()
{
    NMEAReceiver receiver;
    for (int i = 0; i < 4; ++i) {
        const auto utc = QByteArray::number(123500 + 5 * i);
        const uint64_t receipt = receiver.now;
        receiver.feed(gga(utc));
        receiver.now += 100000;
        receiver.feed(GSA);
        receiver.feed("GPVTG,90.0,T,,M,2.0,N,3.6,K");
        // A slow serial link may deliver the timed fields several seconds after the GGA.
        receiver.now += 2100000;
        receiver.feed(rmc(utc));
        receiver.feed(gst(utc));
        QCOMPARE(receiver.receipts.size(), i + 1);
        QVERIFY(receiver.published);
        const auto& navigation = receiver.published->navigation;
        QCOMPARE(navigation.timestampUs, receipt);
        if (i >= 2) {
            QCOMPARE(navigation.verticalDop, 0.6f);
            QCOMPARE(navigation.horizontalAccuracyMeters, 0.5f);
            QCOMPARE(navigation.verticalAccuracyMeters, 0.6f);
            QVERIFY(receiver.published->velocityValid);
            QVERIFY(qAbs(navigation.speedMetersPerSecond - 2 * NMEA::KNOTS_TO_METERS_PER_SECOND) < 1e-5);
        }
        receiver.now += 2800000;
    }
}

void GPSNMEAStreamTest::_missingFollower()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.feed(GSA);
        receiver.now += 1000000;
    }
    const uint64_t receipt = receiver.now;
    receiver.feed(gga("123521"));
    receiver.feed(GSA);
    QCOMPARE(receiver.receipts.size(), 2);
    receiver.now += 1000000;
    receiver.feed(gga("123522"));
    QCOMPARE(receiver.receipts.size(), 3);
    QCOMPARE(receiver.published->navigation.timestampUs, receipt);
    QVERIFY(!receiver.published->velocityValid);
    receiver.feed(GSA);
    QCOMPARE(receiver.receipts.size(), 4);
    QCOMPARE(receiver.published->navigation.timestampUs, receiver.now);
}

void GPSNMEAStreamTest::_allFollowersMissing()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.now += 1000000;
    }
    receiver.feed(gga("123521"));
    QCOMPARE(receiver.receipts.size(), 2);
    receiver.now += 1000000;
    receiver.feed(gga("123522"));
    QCOMPARE(receiver.receipts, (QList<uint64_t>{1000000, 2000000, 3000000, 4000000}));
    receiver.now += 1000000;
    receiver.feed(gga("123523"));
    QCOMPARE(receiver.receipts.size(), 5);
    QCOMPARE(receiver.receipts.last(), receiver.now);
}

void GPSNMEAStreamTest::_duplicateTalkers()
{
    NMEAReceiver receiver;
    for (int report = 1; report <= 4; ++report) {
        // Multiple constellations, with a receiver reporting faster than its printed time advances.
        receiver.feed(gga("123519"));
        receiver.feed(gga("123519").replace(0, 2, "GL"));
        receiver.feed(rmc("123519"));
        receiver.feed(rmc("123519").replace(0, 2, "GA"));
        QCOMPARE(receiver.receipts.size(), report);
        QCOMPARE(receiver.published->navigation.timestampUs, receiver.now);
        receiver.now += 200000;
    }
}

void GPSNMEAStreamTest::_duplicateAccuracyTalkers_data()
{
    QTest::addColumn<bool>("gstFirst");
    QTest::newRow("gga-first") << false;
    QTest::newRow("gst-first") << true;
}

void GPSNMEAStreamTest::_duplicateAccuracyTalkers()
{
    QFETCH(bool, gstFirst);
    NMEAReceiver receiver;
    for (int report = 1; report <= 4; ++report) {
        const auto accuracy = "GPGST,123519,0,0,0,0," + QByteArray::number(report) + ",0,0.6";
        if (!gstFirst) {
            receiver.feed(gga("123519"));
            if (report > 2) {
                QCOMPARE(receiver.receipts.size(), report - 1);
            }
        }
        receiver.feed(accuracy);
        receiver.feed("GLGST,123519,0,0,0,0,9,0,9");
        if (gstFirst) {
            receiver.feed(gga("123519"));
        }
        QCOMPARE(receiver.receipts.size(), report);
        const auto& navigation = receiver.published->navigation;
        QCOMPARE(navigation.timestampUs, receiver.now);
        if (gstFirst || report > 2) {
            QCOMPARE(navigation.horizontalAccuracyMeters, static_cast<float>(report));
            QCOMPARE(navigation.verticalAccuracyMeters, 0.6f);
        } else {
            QVERIFY(std::isnan(navigation.horizontalAccuracyMeters));
        }
        receiver.now += 200000;
    }
}

void GPSNMEAStreamTest::_lossWhileWaiting()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.now += 1000000;
    }
    receiver.feed(gga("123521"));
    QCOMPARE(receiver.receipts.size(), 2);
    receiver.feed("GPRMC,123521,V,,,,,,,230394,,,N");
    receiver.feed("GPGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6");
    receiver.feed("GNGLL,,,,,123521,V");
    receiver.feed(gst("123521"));
    receiver.feed(gga("123521").replace(0, 2, "GL"));
    QCOMPARE(receiver.receipts.size(), 3);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::NoFix);
    receiver.now += 1000000;
    receiver.feed(gga("123522"));
    receiver.feed(rmc("123522"));
    QCOMPARE(receiver.receipts.size(), 4);
    QVERIFY(receiver.published->velocityValid);
    QVERIFY(std::isnan(receiver.published->navigation.horizontalAccuracyMeters));
}

void GPSNMEAStreamTest::_sameTimeRecovery_data()
{
    QTest::addColumn<QByteArrayList>("sentences");
    QTest::newRow("void-rmc") << QByteArrayList{gst("123519"), "GPRMC,123519,V,,,,,,,230394,,,N"};
    QTest::newRow("no-fix-gsa") << QByteArrayList{rmc("123519"), GSA, gst("123519"), "GPGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6"};
}

void GPSNMEAStreamTest::_sameTimeRecovery()
{
    QFETCH(QByteArrayList, sentences);
    NMEAReceiver receiver;
    for (const auto& sentence : sentences) {
        receiver.feed(sentence);
    }
    QCOMPARE(receiver.receipts.size(), 1);
    QCOMPARE(receiver.published->navigation.fixType, GPSFixQuality::NoFix);

    receiver.now += 200000;
    receiver.feed(gga("123519"));
    QCOMPARE(receiver.receipts.size(), 2);
    const auto& navigation = receiver.published->navigation;
    QCOMPARE(navigation.fixType, GPSFixQuality::Fix3D);
    QCOMPARE(navigation.timestampUs, receiver.now);
    QVERIFY(!receiver.published->velocityValid);
    QVERIFY(std::isnan(navigation.verticalDop));
    QVERIFY(std::isnan(navigation.horizontalAccuracyMeters));
    receiver.feed(gga("123519").replace(0, 2, "GL"));
    QCOMPARE(receiver.receipts.size(), 2);
}

void GPSNMEAStreamTest::_unassociatedGsa()
{
    NMEAReceiver receiver;
    receiver.feed(GSA);
    QVERIFY(!receiver.published);
    receiver.feed(gga("123519"));
    QVERIFY(receiver.published);
    QVERIFY(std::isnan(receiver.published->navigation.verticalDop));
    receiver.feed(GSA);
    QCOMPARE(receiver.receipts.size(), 1);
    receiver.now += 1000000;
    receiver.feed(gga("123520"));
    QCOMPARE(receiver.receipts.size(), 2);
    QVERIFY(std::isnan(receiver.published->navigation.verticalDop));
}

void GPSNMEAStreamTest::_boundedFields_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QStringList>("expected");
    QTest::newRow("empty") << QByteArray() << QStringList{QString()};
    QTest::newRow("leading-and-trailing") << QByteArray(",a,") << QStringList{"", "a", ""};
    QTest::newRow("capacity") << QByteArray("a,,b,") << QStringList{"a", "", "b", ""};
    QTest::newRow("overflow") << QByteArray("a,b,c,d,e") << QStringList{};
    QTest::newRow("trailing-overflow") << QByteArray("a,b,c,d,") << QStringList{};
}

void GPSNMEAStreamTest::_boundedFields()
{
    QFETCH(QByteArray, body);
    QFETCH(QStringList, expected);
    std::array<std::string_view, 4> fields;
    const auto count = NMEA::splitFields({body.constData(), static_cast<size_t>(body.size())}, fields);
    QCOMPARE(count, static_cast<size_t>(expected.size()));
    for (size_t index = 0; index < count; ++index) {
        QCOMPARE(QString::fromLatin1(fields[index].data(), fields[index].size()), expected[index]);
    }
    QCOMPARE(NMEA::splitFields("a", {}), size_t(0));
}

void GPSNMEAStreamTest::_positionSourceEquivalence()
{
    const QList<QByteArray> bodies{
        "$GPRMC,092750.000,A,5321.6802,N,00630.3372,W,2.0,31.66,280511,,,A",
        "$GPGSA,A,3,02,,,,,,,,,,,,1.0,1.03,0.6",
        "$GPGST,092750.000,1,1,1,0,3,4,6",
        "$GPVTG,31.66,T,,M,1.08,N,2.0,K",
        "$GPGGA,092750.000,5321.6802,N,00630.3372,W,1,8,1.03,61.7,M,55.2,M,,",
    };
    NMEAReceiver receiver;
    for (const auto& body : bodies) {
        receiver.send(NMEAUtils::repairChecksum(body));
    }
    QVERIFY(receiver.published);
    const auto& navigation = receiver.published->navigation;

    // Passive receivers are the only NMEA position input, so their epoch carries every navigation field.
    const auto observation = GPSObservation::fromNavigation(navigation, receiver.now);
    QCOMPARE(navigation.fixType, GPSPositionReport::FixType::Fix3D);
    QCOMPARE(observation.fixQuality, GPSObservation::FixQuality::Fix3D);
    QVERIFY(qAbs(navigation.latitudeDegrees - 53.36133667) < 1e-6);
    QVERIFY(qAbs(navigation.longitudeDegrees + 6.50562) < 1e-6);
    QVERIFY(qAbs(navigation.altitudeMslMeters - 61.7) < 1e-9);
    QCOMPARE(observation.altitudeDatum, GPSAltitudeDatum::MeanSeaLevel);
    QCOMPARE(navigation.satellitesUsed, std::optional<uint8_t>(8));
    QCOMPARE(observation.satellitesUsed, std::optional<int>(8));
    QCOMPARE(navigation.horizontalDop, 1.03f);
    QCOMPARE(navigation.verticalDop, 0.6f);
    QCOMPARE(navigation.horizontalAccuracyMeters, 5.0f);
    QCOMPARE(navigation.verticalAccuracyMeters, 6.0f);
    QCOMPARE(observation.position.attribute(QGeoPositionInfo::HorizontalAccuracy), 5.0);
    QCOMPARE(observation.position.attribute(QGeoPositionInfo::VerticalAccuracy), 6.0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSNMEAStreamTest, TestLabel::Unit)
