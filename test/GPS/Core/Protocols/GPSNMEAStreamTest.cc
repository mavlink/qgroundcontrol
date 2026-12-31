#include "GPSNMEAStreamTest.h"

#include <algorithm>
#include <array>
#include <chrono>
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
#include "PropertyTesting.h"
#include "Protocols/Support/GPSEventSummary.h"
#include "Protocols/Support/GPSProtocolTestData.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "Protocols/Support/ReceiverBench.h"

using namespace GPSTest;
using namespace std::chrono_literals;

namespace {

/// Standard NMEA through the runtime: the composition an ASCII family without vendor sentences uses.
class NMEAStreamFamily final : public GPSFamilyProtocol
{
public:
    bool configure(GPSCommandChannel&, GPSConfig, unsigned&) override { return true; }

    GPSReceiveUpdates onFrame(const GPSFrame& frame, GPSDecodeContext& context) override { return nmea.onFrame(frame, context); }

    void flush(GPSDecodeContext& context) override { nmea.flush(context); }

    GPSNMEAStream nmea;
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

struct NMEAReceiver : EventLog
{
    GPSTestClock clock{GPSTestClock::START_US};
    GPSProtocolRuntime runtime{NMEA_FAMILY, std::make_unique<NMEAStreamFamily>(), makeGPSRuntimeTestIO(clock), observer()};

    GPSNMEAStream& stream() { return static_cast<NMEAStreamFamily&>(runtime.protocol()).nmea; }
    void feed(QByteArrayView body) { (void) runtime.consume(bytesOf(nmeaBytes(body))); }
    size_t positionCount() const { return count<GPSDecodedPosition>(); }

    void feedChunks(std::span<const uint8_t> bytes, size_t chunk)
    {
        while (!bytes.empty()) {
            const auto size = std::min(chunk, bytes.size());
            (void) runtime.consume(bytes.first(size));
            bytes = bytes.subspan(size);
        }
        (void) runtime.consume({});
    }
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

}  // namespace

void GPSNMEAStreamTest::_chunkingIndependence_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<int>("chunk");
    QTest::addColumn<QStringList>("expected");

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
    QStringList navigationInputs{QStringLiteral("gga.nmea"), QStringLiteral("gns.nmea"), QStringLiteral("fixture-gga.nmea"), QStringLiteral("fixture-synthetic-gga.nmea"),
                                 QStringLiteral("synthetic-epochs")};
    for (const auto& [name, bytes] : inputs) {
        QVERIFY2(!bytes.isEmpty(), qPrintable(name));
        NMEAReceiver reference;
        reference.feedChunks(bytesOf(bytes), bytes.size());
        if (navigationInputs.removeOne(name)) {
            QVERIFY2(reference.positionCount() > 0, qPrintable(name));
        }
        const auto expected = eventSummaries(reference.events);
        for (const int chunk : {1, 7, 150}) {
            QTest::addRow("%s-%d", qPrintable(name), chunk) << bytes << chunk << expected;
        }
    }
    QVERIFY2(navigationInputs.isEmpty(), qPrintable(navigationInputs.join(QStringLiteral(", "))));
}

void GPSNMEAStreamTest::_chunkingIndependence()
{
    QFETCH(QByteArray, bytes);
    QFETCH(int, chunk);
    QFETCH(QStringList, expected);
    NMEAReceiver receiver;
    receiver.feedChunks(bytesOf(bytes), chunk);
    QCOMPARE(eventSummaries(receiver.events), expected);
}

void GPSNMEAStreamTest::_limitsReceiveToSatelliteDeadline()
{
    NMEAReceiver receiver;
    QCOMPARE(receiver.stream().limitReceiveTimeout(5s, receiver.clock.nowUs()), 5s);
    receiver.feed("GPGSV,2,1,05,01,40,083,46,02,17,308,41,03,07,344,39,04,22,228,45");
    // An incomplete multipart view is published once idle, so a receive may not block past that.
    const auto limited = receiver.stream().limitReceiveTimeout(5s, receiver.clock.nowUs());
    QVERIFY(limited > 0ms);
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
    QCOMPARE(receiver.positionCount(), 0);
    receiver.feed(gga(firstUtc));
    QVERIFY(receiver.positionCount() > 0);
    QCOMPARE(receiver.position.navigation.horizontalAccuracyMeters, 0.5f);
    QCOMPARE(receiver.position.navigation.verticalDop, 0.6f);
    receiver.clock.advanceBy(elapsedUs);
    receiver.feed(gga(nextUtc));
    QCOMPARE(receiver.positionCount(), 2);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
    QCOMPARE(receiver.position.navigation.horizontalDop, 0.9f);
    QVERIFY(std::isnan(receiver.position.navigation.verticalDop));
    QVERIFY(std::isnan(receiver.position.navigation.horizontalAccuracyMeters));
    QVERIFY(!receiver.position.velocityValid);
}

void GPSNMEAStreamTest::_gsaHdopFallback()
{
    NMEAReceiver receiver;
    receiver.feed(rmc("123519"));
    receiver.feed(GSA);
    receiver.feed(gga("123519").replace(",0.9,", ",,"));
    QCOMPARE(receiver.positionCount(), 1);
    const auto& navigation = receiver.position.navigation;
    QCOMPARE(navigation.horizontalDop, 0.8f);
    QVERIFY(GPSObservation::fromNavigation(navigation, receiver.clock.nowUs()).usable());

    receiver.feed(rmc("123520"));
    receiver.feed(GSA);
    receiver.feed(gga("123520"));
    QCOMPARE(receiver.position.navigation.horizontalDop, 0.9f);
}

void GPSNMEAStreamTest::_fixDimension_data()
{
    QTest::addColumn<QByteArrayList>("sentences");
    QTest::addColumn<GPSFixQuality>("expected");
    const QByteArray flat = QByteArray(GSA).replace(",A,3,", ",A,2,");
    const QByteArray differential = gga("123519").replace(",E,1,", ",E,2,");
    QTest::newRow("three-dimensional") << QByteArrayList{rmc("123519"), GSA, gga("123519")} << GPSFixQuality::Fix3D;
    QTest::newRow("two-dimensional") << QByteArrayList{rmc("123519"), flat, gga("123519")} << GPSFixQuality::Fix2D;
    // Only an autonomous fix takes the dimension.
    QTest::newRow("differential") << QByteArrayList{rmc("123519"), flat, differential} << GPSFixQuality::Differential;
    // Once two epochs had a GSA after their GGA, the next waits for its own.
    QTest::newRow("after-position") << QByteArrayList{gga("123519"), flat, gga("123520"), flat, gga("123521"), flat} << GPSFixQuality::Fix2D;
}

void GPSNMEAStreamTest::_fixDimension()
{
    QFETCH(QByteArrayList, sentences);
    QFETCH(GPSFixQuality, expected);
    NMEAReceiver receiver;
    for (const auto& sentence : sentences) {
        receiver.feed(sentence);
        receiver.clock.advanceBy(100ms);
    }
    QCOMPARE(receiver.position.navigation.fixType, expected);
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
        const auto receipt = receiver.clock.nowUs();
        if (ggaFirst) {
            receiver.feed(gga(utc));
            receiver.feed(gga(utc).replace(0, 2, "GA"));
            receiver.clock.advanceBy(800ms);
        }
        receiver.feed(gns(utc));
        receiver.feed("GPGNS," + utc + ",,,,,,7,,,,5.2,23");
        if (ggaLast) {
            receiver.feed(gga(utc));
        }
        QCOMPARE(receiver.positionCount(), i + 1);
        const auto& navigation = receiver.position.navigation;
        QCOMPARE(navigation.timestampUs, receipt);
        QCOMPARE(navigation.fixType, GPSFixQuality::Fix3D);
        QCOMPARE(navigation.altitudeMslMeters, 100.0);
        QCOMPARE(navigation.altitudeEllipsoidMeters, 110.0);
        QCOMPARE(navigation.horizontalAccuracyMeters, 0.5f);
        QVERIFY(receiver.position.velocityValid);
        // After two consistent epochs the receiver waits for a combined count that follows a GPS-only count.
        QCOMPARE(navigation.satellitesUsed.value_or(0), ggaFirst && i < 2 ? 8 : 14);
        receiver.clock.advanceTo(receipt + 1000000);
    }
    if (ggaFirst) {
        // An absent GNS must not hold the GGA past the next position, even when the order changes.
        receiver.feed(gga("123504"));
        QCOMPARE(receiver.positionCount(), 4);
        receiver.clock.advanceBy(1s);
        receiver.feed(gns("123505"));
        QCOMPARE(receiver.positionCount(), 6);
        QCOMPARE(receiver.reports<GPSDecodedPosition>().at(4).navigation.timestampUs, receiver.clock.nowUs() - 1000000);
        QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
        QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(14));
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
        const auto receipt = receiver.clock.nowUs();
        for (const auto& body : burst) {
            receiver.feed(body);
            receiver.clock.advanceBy(10ms);
        }
        QCOMPARE(receiver.positionCount(), i + 1);
        QCOMPARE(receiver.position.navigation.timestampUs, receipt);
        QCOMPARE(receiver.position.navigation.satellitesUsed.value_or(0), i < 2 ? initialCount : 14);
        receiver.clock.advanceTo(receipt + 200000);
    }
}

void GPSNMEAStreamTest::_gnsScopedLoss_data()
{
    QTest::addColumn<QByteArrayList>("burst");
    const auto combinedGga = gga("123519").replace(0, 2, "GN").replace(",1,08,", ",4,08,");
    const QByteArray fixed("GNGNS,123519,4807.038,N,01131.000,E,NFR,14,0.9,100.0,10.0,,");
    const auto addOrders = [&](const char* name, const QByteArray& loss) {
        QTest::addRow("%s-loss-gga-gns", name) << QByteArrayList{loss, combinedGga, fixed};
        QTest::addRow("%s-gga-loss-gns", name) << QByteArrayList{combinedGga, loss, fixed};
        QTest::addRow("%s-gga-gns-loss", name) << QByteArrayList{combinedGga, fixed, loss};
        QTest::addRow("%s-loss-gns-gga", name) << QByteArrayList{loss, fixed, combinedGga};
        QTest::addRow("%s-gns-loss-gga", name) << QByteArrayList{fixed, loss, combinedGga};
        QTest::addRow("%s-gns-gga-loss", name) << QByteArrayList{fixed, combinedGga, loss};
        QTest::addRow("%s-gns-only", name) << QByteArrayList{loss, fixed, loss};
    };
    addOrders("system-id", "GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,1");
    addOrders("talker", "GPGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99");
    addOrders("single-gns", "GPGNS,123519,,,,,NN,00,,,,,");
}

void GPSNMEAStreamTest::_gnsScopedLoss()
{
    QFETCH(QByteArrayList, burst);
    NMEAReceiver receiver;
    for (int i = 0; i < 4; ++i) {
        receiver.feed(rmc("123519").replace(0, 2, "GN"));
        for (const auto& body : burst) {
            receiver.feed(body);
        }
        QCOMPARE(receiver.positionCount(), i + 1);
        QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::RTKFixed);
        QVERIFY(receiver.position.velocityValid);
        QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().usedCount, std::optional<int>(14));
        receiver.clock.advanceBy(200ms);
    }
    receiver.feed("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99");
    QCOMPARE(receiver.positionCount(), 5);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
    QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(0));
}

void GPSNMEAStreamTest::_gnsSingleSystemLoss()
{
    NMEAReceiver receiver;
    receiver.feed("GPGNS,123519,4807.038,N,01131.000,E,AN,08,0.9,100.0,10.0,,");
    receiver.feed("GPGNS,123520,,,,,NN,00,,,,,");
    QCOMPARE(receiver.positionCount(), 2);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
    QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().usedCount, std::optional<int>(0));
}

void GPSNMEAStreamTest::_gnsSwitchToSingleSystem()
{
    NMEAReceiver receiver;
    receiver.feed(gns("123519"));
    receiver.feed("GPGNS,123520,4807.038,N,01131.000,E,AN,08,0.9,100.0,10.0,,");
    QCOMPARE(receiver.positionCount(), 2);
    for (int i = 0; i < 3; ++i) {
        receiver.feed("GPGNS," + QByteArray::number(123521 + i) + ",,,,,NN,00,,,,,");
        QCOMPARE(receiver.positionCount(), 3 + i);
        QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
        QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().usedCount, std::optional<int>(0));
    }
    receiver.feed(gns("123524"));
    QCOMPARE(receiver.positionCount(), 6);
    QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(14));
    receiver.clock.advanceBy(6s);
    receiver.feed("GPGNS,123530,,,,,NN,00,,,,,");
    QCOMPARE(receiver.positionCount(), 7);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
}

void GPSNMEAStreamTest::_gnsRecovery_data()
{
    QTest::addColumn<QByteArray>("loss");
    QTest::addColumn<bool>("combinedCanRecover");
    QTest::newRow("gps-gsa") << QByteArray("GPGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99") << true;
    QTest::newRow("gps-gns") << QByteArray("GPGNS,123519,,,,,NN,00,,,,,") << true;
    QTest::newRow("receiver-gsa") << QByteArray("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99") << false;
}

void GPSNMEAStreamTest::_gnsRecovery()
{
    QFETCH(QByteArray, loss);
    QFETCH(bool, combinedCanRecover);
    NMEAReceiver receiver;
    for (int i = 0; i < 4; ++i) {
        receiver.feed(gga("123519"));
        receiver.feed(loss);
        if (i == 0 || !combinedCanRecover) {
            // Until a combined fix has arrived, the GPS-only loss is the best available information.
            QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
        }
        receiver.feed(gns("123519").replace("NAAN", "NFR"));
        if (combinedCanRecover) {
            QCOMPARE(receiver.positionCount(), i + 3);
            QCOMPARE(receiver.position.navigation.fixType, i == 0 ? GPSFixQuality::RTKFixed : GPSFixQuality::Fix3D);
            QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().usedCount, std::optional<int>(14));
        } else {
            QCOMPARE(receiver.positionCount(), 2 * (i + 1));
            QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
        }
        receiver.clock.advanceBy(200ms);
    }
}

void GPSNMEAStreamTest::_gnsCounts_data()
{
    QTest::addColumn<QByteArray>("count");
    QTest::addColumn<int>("expected");
    QTest::addColumn<bool>("waitForCount");
    QTest::newRow("omitted") << QByteArray() << 8 << false;
    QTest::newRow("reserved") << QByteArray("255") << 8 << false;
    QTest::newRow("zero") << QByteArray("00") << 0 << true;
    QTest::newRow("reported") << QByteArray("14") << 14 << true;
}

void GPSNMEAStreamTest::_gnsCounts()
{
    QFETCH(QByteArray, count);
    QFETCH(int, expected);
    QFETCH(bool, waitForCount);
    NMEAReceiver receiver;
    for (int i = 0; i < 3; ++i) {
        const auto utc = QByteArray::number(123519 + i);
        receiver.feed(gga(utc));
        const bool waiting = i == 2 && waitForCount;
        QCOMPARE(receiver.positionCount(), waiting ? i : i + 1);
        receiver.feed(gns(utc).replace(",14,", "," + count + ","));
        QCOMPARE(receiver.positionCount(), i + 1);
        QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().usedCount, std::optional<int>(expected));
        QCOMPARE(receiver.position.navigation.satellitesUsed.value_or(255), waiting ? expected : 8);
        receiver.clock.advanceBy(1s);
    }
    if (waitForCount) {
        receiver.feed(gga("123522"));
        QCOMPARE(receiver.positionCount(), 3);
        receiver.feed(gns("123522").replace(",14,", ",255,"));
        QCOMPARE(receiver.positionCount(), 4);
        QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(8));
        receiver.feed(gga("123523"));
        QCOMPARE(receiver.positionCount(), 5);
    }
}

void GPSNMEAStreamTest::_gnsReset()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(gns(utc));
        receiver.clock.advanceBy(1s);
    }
    receiver.feed(gst("123521"));
    receiver.feed(gga("123521"));
    QCOMPARE(receiver.positionCount(), 2);
    receiver.stream().reset(receiver.runtime.stream());
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123522"));
    QCOMPARE(receiver.positionCount(), 3);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
    QVERIFY(std::isnan(receiver.position.navigation.horizontalAccuracyMeters));
    QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(8));
}

void GPSNMEAStreamTest::_recoverAfterCorruptFrame()
{
    RC_QT_PROP("the first good fix after a damaged sentence survives arbitrary read boundaries", [] {
        QByteArray damaged = nmeaBytes(gns("123519"));
        const auto offset = *rc::gen::inRange(1, static_cast<int>(damaged.indexOf('*')));
        if (*rc::gen::arbitrary<bool>()) {
            damaged.truncate(offset);
        } else {
            damaged[offset] ^= 1;
        }
        const QByteArray input = damaged + nmeaBytes(gga("123520"));
        const int chunk = *rc::gen::inRange(1, static_cast<int>(input.size()) + 1);
        NMEAReceiver receiver;
        receiver.feedChunks(bytesOf(input), chunk);
        RC_ASSERT(receiver.positionCount() == 1);
        RC_ASSERT(receiver.position.navigation.satellitesUsed.value_or(0) == 8);
    });
}

void GPSNMEAStreamTest::_malformedFixReports_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::newRow("gns-time") << gns("246100");
    QTest::newRow("gga-time") << gga("bad");
    QTest::newRow("gns-short") << QByteArray("GNGNS,123520,,,,,NNN");
    QTest::newRow("gns-loss-time") << QByteArray("GNGNS,250000,,,,,NNN,00,,,,,");
    QTest::newRow("rmc-loss-time") << QByteArray("GPRMC,999999,V,,,,,,,230394,,,N");
    QTest::newRow("gll-loss-time") << QByteArray("GPGLL,,,,,999999,V");
    QTest::newRow("gsa-short") << QByteArray("GNGSA,A,1");
    QTest::newRow("gsa-system") << QByteArray("GNGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,X");
    QTest::newRow("gsa-satellite") << QByteArray("GNGSA,A,1,9999,,,,,,,,,,,,99.99,99.99,99.99");
}

void GPSNMEAStreamTest::_malformedFixReports()
{
    QFETCH(QByteArray, body);
    NMEAReceiver receiver;
    receiver.feed(gga("123519"));
    receiver.feed(body);
    QCOMPARE(receiver.count<GPSDecodedSatelliteUsage>(), 1);
    QCOMPARE(receiver.positionCount(), 1);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::Fix3D);
    receiver.feed("GNGNS,,,,,,NNN,00,,,,,");
    QCOMPARE(receiver.positionCount(), 2);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
}

void GPSNMEAStreamTest::_delayedNavigation_data()
{
    QTest::addColumn<QByteArray>("current");
    QTest::addColumn<QByteArray>("delayed");
    const auto fix = gns("010000");
    QTest::newRow("older-gns") << gga("010000") << gns("005959");
    QTest::newRow("older-gga") << fix << gga("005959");
    QTest::newRow("older-gns-loss") << fix << QByteArray("GNGNS,005959,,,,,NNN,00,,,,,");
    QTest::newRow("older-gga-loss") << fix << QByteArray("GPGGA,005959,,,,,0,00,,,M,,M,,");
    QTest::newRow("older-rmc-loss") << fix << QByteArray("GPRMC,005959,V,,,,,,,230394,,,N");
    QTest::newRow("older-gll-loss") << fix << QByteArray("GPGLL,,,,,005959,V");
    QTest::newRow("older-fix-after-loss") << QByteArray("GNGNS,010000,,,,,NNN,00,,,,,") << gns("005959");
    QTest::newRow("previous-day") << gns("000000.1") << gga("235959.9");
}

void GPSNMEAStreamTest::_delayedNavigation()
{
    QFETCH(QByteArray, current);
    QFETCH(QByteArray, delayed);
    NMEAReceiver receiver;
    receiver.feed(current);
    QCOMPARE(receiver.positionCount(), 1);
    receiver.feed("GLGSV,1,1,01,65,40,083,46");
    receiver.clock.advanceBy(10ms);
    receiver.feed(delayed);
    QCOMPARE(receiver.positionCount(), 1);
    QCOMPARE(receiver.count<GPSDecodedSatelliteUsage>(), 1);
    QCOMPARE(receiver.count<GPSDecodedSatellites>(), 0);
    receiver.feed(gns("010001"));
    QCOMPARE(receiver.positionCount(), 2);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::Fix3D);
    QCOMPARE(receiver.count<GPSDecodedSatellites>(), 1);
}

void GPSNMEAStreamTest::_receiverClockReset()
{
    NMEAReceiver receiver;
    receiver.feed(gns("235959.9"));
    receiver.feed(gga("000000.1"));
    QCOMPARE(receiver.positionCount(), 2);
    receiver.feed(gns("000001"));
    receiver.clock.advanceBy(10s);
    receiver.feed(gns("000000"));
    QCOMPARE(receiver.positionCount(), 4);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
    receiver.stream().reset(receiver.runtime.stream());
    receiver.feed(gga("235959"));
    QCOMPARE(receiver.positionCount(), 5);
    receiver.feed(gns("235959"));
    receiver.feed(gga("000000"));
    receiver.feed(gns("000000"));
    receiver.feed(gga("000001"));
    QCOMPARE(receiver.positionCount(), 6);
    // The interrupted burst must not be published or teach the reset receiver to wait.
    receiver.clock.advanceBy(10s);
    receiver.feed(gga("000000"));
    QCOMPARE(receiver.positionCount(), 7);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
    const auto receipt = receiver.clock.nowUs();
    receiver.clock.advanceBy(6s);
    receiver.feed(gns("000000"));
    QCOMPARE(receiver.positionCount(), 7);
    QCOMPARE(receiver.latest<GPSDecodedSatelliteUsage>().positionTimestampUs, receipt);
}

void GPSNMEAStreamTest::_gnsFixLoss()
{
    NMEAReceiver receiver;
    receiver.feed(gns("123519"));
    receiver.feed("GNGNS,123520,,,,,NNNN,00,,,,,");
    receiver.feed("GPGGA,123520,,,,,0,00,,,M,,M,,");
    receiver.feed("GNRMC,123520,V,,,,,,,230394,,,N");
    QCOMPARE(receiver.positionCount(), 2);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
    QCOMPARE(receiver.position.navigation.satellitesUsed, std::optional<uint8_t>(0));
    QVERIFY(std::isnan(receiver.position.navigation.latitudeDegrees));
    receiver.feed(gns("123520"));
    QCOMPARE(receiver.positionCount(), 3);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::Fix3D);
}

void GPSNMEAStreamTest::_lateNavigationFields()
{
    NMEAReceiver receiver;
    for (int i = 0; i < 4; ++i) {
        const auto utc = QByteArray::number(123500 + 5 * i);
        const uint64_t receipt = receiver.clock.nowUs();
        receiver.feed(gga(utc));
        receiver.clock.advanceBy(100ms);
        receiver.feed(GSA);
        receiver.feed("GPVTG,90.0,T,,M,2.0,N,3.6,K");
        // A slow serial link may deliver the timed fields several seconds after the GGA.
        receiver.clock.advanceBy(2100ms);
        receiver.feed(rmc(utc));
        receiver.feed(gst(utc));
        QCOMPARE(receiver.positionCount(), i + 1);
        const auto& navigation = receiver.position.navigation;
        QCOMPARE(navigation.timestampUs, receipt);
        if (i >= 2) {
            QCOMPARE(navigation.verticalDop, 0.6f);
            QCOMPARE(navigation.horizontalAccuracyMeters, 0.5f);
            QCOMPARE(navigation.verticalAccuracyMeters, 0.6f);
            QVERIFY(receiver.position.velocityValid);
            QVERIFY(qAbs(navigation.speedMetersPerSecond - 2 * NMEA::KNOTS_TO_METERS_PER_SECOND) < 1e-5);
        }
        receiver.clock.advanceBy(2800ms);
    }
}

void GPSNMEAStreamTest::_missingFollower()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.feed(GSA);
        receiver.clock.advanceBy(1s);
    }
    const uint64_t receipt = receiver.clock.nowUs();
    receiver.feed(gga("123521"));
    receiver.feed(GSA);
    QCOMPARE(receiver.positionCount(), 2);
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123522"));
    QCOMPARE(receiver.positionCount(), 3);
    QCOMPARE(receiver.position.navigation.timestampUs, receipt);
    QVERIFY(!receiver.position.velocityValid);
    receiver.feed(GSA);
    QCOMPARE(receiver.positionCount(), 4);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
}

void GPSNMEAStreamTest::_allFollowersMissing()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.clock.advanceBy(1s);
    }
    receiver.feed(gga("123521"));
    QCOMPARE(receiver.positionCount(), 2);
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123522"));
    const auto positions = receiver.reports<GPSDecodedPosition>();
    QCOMPARE(positions.size(), 4);
    for (size_t i = 0; i < positions.size(); ++i) {
        QCOMPARE(positions[i].navigation.timestampUs, GPSTestClock::START_US + i * 1000000);
    }
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123523"));
    QCOMPARE(receiver.positionCount(), 5);
    QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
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
        QCOMPARE(receiver.positionCount(), report);
        QCOMPARE(receiver.position.navigation.timestampUs, receiver.clock.nowUs());
        receiver.clock.advanceBy(200ms);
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
                QCOMPARE(receiver.positionCount(), report - 1);
            }
        }
        receiver.feed(accuracy);
        receiver.feed("GLGST,123519,0,0,0,0,9,0,9");
        if (gstFirst) {
            receiver.feed(gga("123519"));
        }
        QCOMPARE(receiver.positionCount(), report);
        const auto& navigation = receiver.position.navigation;
        QCOMPARE(navigation.timestampUs, receiver.clock.nowUs());
        if (gstFirst || report > 2) {
            QCOMPARE(navigation.horizontalAccuracyMeters, static_cast<float>(report));
            QCOMPARE(navigation.verticalAccuracyMeters, 0.6f);
        } else {
            QVERIFY(std::isnan(navigation.horizontalAccuracyMeters));
        }
        receiver.clock.advanceBy(200ms);
    }
}

void GPSNMEAStreamTest::_lossWhileWaiting()
{
    NMEAReceiver receiver;
    for (const auto* utc : {"123519", "123520"}) {
        receiver.feed(gga(utc));
        receiver.feed(rmc(utc));
        receiver.clock.advanceBy(1s);
    }
    receiver.feed(gga("123521"));
    QCOMPARE(receiver.positionCount(), 2);
    receiver.feed("GPRMC,123521,V,,,,,,,230394,,,N");
    receiver.feed("GPGSA,A,1,,,,,,,,,,,,,1.0,0.8,0.6");
    receiver.feed("GNGLL,,,,,123521,V");
    receiver.feed(gst("123521"));
    receiver.feed(gga("123521").replace(0, 2, "GL"));
    QCOMPARE(receiver.positionCount(), 3);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123522"));
    receiver.feed(rmc("123522"));
    QCOMPARE(receiver.positionCount(), 4);
    QVERIFY(receiver.position.velocityValid);
    QVERIFY(std::isnan(receiver.position.navigation.horizontalAccuracyMeters));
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
    QCOMPARE(receiver.positionCount(), 1);
    QCOMPARE(receiver.position.navigation.fixType, GPSFixQuality::NoFix);

    receiver.clock.advanceBy(200ms);
    receiver.feed(gga("123519"));
    QCOMPARE(receiver.positionCount(), 2);
    const auto& navigation = receiver.position.navigation;
    QCOMPARE(navigation.fixType, GPSFixQuality::Fix3D);
    QCOMPARE(navigation.timestampUs, receiver.clock.nowUs());
    QVERIFY(!receiver.position.velocityValid);
    QVERIFY(std::isnan(navigation.verticalDop));
    QVERIFY(std::isnan(navigation.horizontalAccuracyMeters));
    receiver.feed(gga("123519").replace(0, 2, "GL"));
    QCOMPARE(receiver.positionCount(), 2);
}

void GPSNMEAStreamTest::_unassociatedGsa()
{
    NMEAReceiver receiver;
    receiver.feed(GSA);
    QCOMPARE(receiver.positionCount(), 0);
    receiver.feed(gga("123519"));
    QVERIFY(receiver.positionCount() > 0);
    QVERIFY(std::isnan(receiver.position.navigation.verticalDop));
    receiver.feed(GSA);
    QCOMPARE(receiver.positionCount(), 1);
    receiver.clock.advanceBy(1s);
    receiver.feed(gga("123520"));
    QCOMPARE(receiver.positionCount(), 2);
    QVERIFY(std::isnan(receiver.position.navigation.verticalDop));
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

void GPSNMEAStreamTest::_positionSourceEquivalence_data()
{
    QTest::addColumn<QByteArray>("fix");
    QTest::newRow("gga") << QByteArray("GPGGA,092750.000,5321.6802,N,00630.3372,W,1,8,1.03,61.7,M,55.2,M,,");
    QTest::newRow("gns") << QByteArray("GNGNS,092750.000,5321.6802,N,00630.3372,W,NA,8,1.03,61.7,55.2,,");
}

void GPSNMEAStreamTest::_positionSourceEquivalence()
{
    QFETCH(QByteArray, fix);
    const QList<QByteArray> bodies{
        "GPRMC,092750.000,A,5321.6802,N,00630.3372,W,2.0,31.66,280511,,,A",
        "GPGSA,A,3,02,,,,,,,,,,,,1.0,1.03,0.6",
        "GPGST,092750.000,1,1,1,0,3,4,6",
        "GPVTG,31.66,T,,M,1.08,N,2.0,K",
        fix,
    };
    NMEAReceiver receiver;
    for (const auto& body : bodies) {
        receiver.feed(body);
    }
    QCOMPARE(receiver.positionCount(), 1);
    const auto& navigation = receiver.position.navigation;

    // Passive receivers are the only NMEA position input, so their epoch carries every navigation field.
    const auto observation = GPSObservation::fromNavigation(navigation, receiver.clock.nowUs());
    QCOMPARE(navigation.fixType, GPSPositionReport::FixType::Fix3D);
    QCOMPARE(observation.fixQuality, GPSObservation::FixQuality::Fix3D);
    QVERIFY(qAbs(navigation.latitudeDegrees - 53.36133667) < 1e-6);
    QVERIFY(qAbs(navigation.longitudeDegrees + 6.50562) < 1e-6);
    QVERIFY(qAbs(navigation.altitudeMslMeters - 61.7) < 1e-9);
    QCOMPARE(observation.altitudeDatum, GPSAltitudeDatum::MeanSeaLevel);
    QCOMPARE(observation.altitudeEllipsoidMeters, std::optional<double>(116.9));
    QCOMPARE(navigation.satellitesUsed, std::optional<uint8_t>(8));
    QCOMPARE(observation.satellitesUsed, std::optional<int>(8));
    QCOMPARE(navigation.horizontalDop, 1.03f);
    QCOMPARE(navigation.verticalDop, 0.6f);
    QCOMPARE(navigation.horizontalAccuracyMeters, 5.0f);
    QCOMPARE(navigation.verticalAccuracyMeters, 6.0f);
    QCOMPARE(observation.position.attribute(QGeoPositionInfo::HorizontalAccuracy), 5.0);
    QCOMPARE(observation.position.attribute(QGeoPositionInfo::VerticalAccuracy), 6.0);
}

UT_REGISTER_TEST(GPSNMEAStreamTest)
