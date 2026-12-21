#include "RTCMStreamContentTest.h"

#include <QtTest/QTest>

#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTCMStreamContent.h"

namespace {

using Observed = RTCMStreamContent::Observed;
using Problem = RTCMStreamContent::Problem;

constexpr qint64 WINDOW = RTCMStreamContent::WINDOW.count();
constexpr qint64 START = 100000;

const QByteArray STATION_FRAME = GPSTest::rtcmStation1005();

/// The 1005 frame of a base station that has no position yet: its coordinates are zero.
QByteArray unsetStationFrame()
{
    QByteArray payload(19, '\0');
    payload[0] = static_cast<char>(1005 >> 4);
    payload[1] = static_cast<char>((1005 & 0x0f) << 4);
    return GPSTest::rtcmBytes(payload);
}

/// Records @a frames every second from START for @a seconds.
void recordEachSecond(RTCMStreamContent& content, const QList<QByteArray>& frames, int seconds, qint64 from = START)
{
    for (int second = 0; second < seconds; ++second) {
        for (const QByteArray& frame : frames) {
            content.record(frame, from + second * 1000);
        }
    }
}

}  // namespace

void RTCMStreamContentTest::_listsObservedConstellations()
{
    RTCMStreamContent content;
    QVERIFY(content.observed(START).isEmpty());

    // Order by constellation and skip messages without satellites.
    content.record(GPSTest::rtcmMsmFrame(1127, 11), START);
    content.record(GPSTest::rtcmMsmFrame(1097, 0), START);
    content.record(GPSTest::rtcmMsmFrame(1074, 9), START);
    content.record(GPSTest::rtcmLegacyObservation(1012), START);
    content.record(STATION_FRAME, START);
    content.record(GPSTest::rtcmMessage(1230, 8), START);
    const QList<Observed> all{{GPSConstellation::GPS, 9}, {GPSConstellation::GLONASS, 1}, {GPSConstellation::BeiDou, 11}};
    QCOMPARE(content.observed(START), all);

    // A constellation whose observations stop is listed for the window after its last one.
    content.record(GPSTest::rtcmMsmFrame(1074, 8, 1000), START + 20000);
    QCOMPARE(content.observed(START + WINDOW - 1), QList<Observed>({{GPSConstellation::GPS, 8}, all.at(1), all.at(2)}));
    QCOMPARE(content.observed(START + WINDOW), QList<Observed>({{GPSConstellation::GPS, 8}}));
    QVERIFY(content.observed(START + 20000 + WINDOW).isEmpty());
}

void RTCMStreamContentTest::_countsTheSatellitesOfAnEpoch()
{
    RTCMStreamContent content;
    const auto gpsSatellites = [&content](qint64 now) {
        const QList<Observed> observed = content.observed(now);
        return observed.size() == 1 && observed.first().constellation == GPSConstellation::GPS ? observed.first().satellites : -1;
    };
    // An epoch that takes two messages has the satellites of both, and so does one sent as MSM4 and as MSM7.
    content.record(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 0xf800000000000000, .epochTime = 5000}), START);
    QCOMPARE(gpsSatellites(START), 5);
    content.record(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 0x0700000000000000, .epochTime = 5000}), START);
    QCOMPARE(gpsSatellites(START), 8);
    content.record(GPSTest::rtcmMsmFrame(1074, {.satelliteMask = 0xff00000000000000, .epochTime = 5000}), START);
    QCOMPARE(gpsSatellites(START), 8);

    // The next epoch counts its own satellites.
    content.record(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 0x00f0000000000000, .epochTime = 6000}), START + 1000);
    QCOMPARE(gpsSatellites(START + 1000), 4);

    // Legacy counts do not add to MSM totals or overwrite a newer report.
    content.record(GPSTest::rtcmLegacyObservation(1004, 9), START + 1000);
    QCOMPARE(gpsSatellites(START + 1000), 4);
    content.record(GPSTest::rtcmLegacyObservation(1004, 7), START + 2000);
    content.record(GPSTest::rtcmLegacyObservation(1001, 5), START + 1500);
    QCOMPARE(gpsSatellites(START + 2000), 7);
    content.record(GPSTest::rtcmMsmFrame(1074, 3, 7000), START + 2000);
    QCOMPARE(gpsSatellites(START + 2000), 3);
}

void RTCMStreamContentTest::_countsOnlyObservedSatellites()
{
    RTCMStreamContent content;
    using GPSTest::rtcmMsmFrame;
    const auto mask = GPSTest::rtcmMsmSatellites(6);
    content.record(rtcmMsmFrame(1077, {.satelliteMask = mask, .cellMask = 0}), START);
    content.record(rtcmMsmFrame(1077, {.satelliteMask = mask, .signalMask = 0}), START);
    QVERIFY(content.observed(START).isEmpty());
    content.record(rtcmMsmFrame(1077, {.satelliteMask = mask, .signalMask = 3, .cellMask = 0b100011}), START);
    QCOMPARE(content.observed(START), QList<Observed>({{GPSConstellation::GPS, 2}}));

    // Identical epoch numbers from another station or a much later frame don't extend the old mask.
    content.record(rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 2}), START + 1);
    content.record(rtcmMsmFrame(1077, 12), START);
    QCOMPARE(content.observed(START + 1), QList<Observed>({{GPSConstellation::GPS, 1}}));
    content.record(rtcmMsmFrame(1077, {.satelliteMask = mask, .stationId = 2}), START + WINDOW + 1);
    QCOMPARE(content.observed(START + WINDOW + 1), QList<Observed>({{GPSConstellation::GPS, 6}}));
}

void RTCMStreamContentTest::_legacyObservations_data()
{
    QTest::addColumn<int>("messageId");
    for (const int id : {1001, 1002, 1003, 1004, 1009, 1010, 1011, 1012}) {
        QTest::newRow(qPrintable(QString::number(id))) << id;
    }
}

void RTCMStreamContentTest::_legacyObservations()
{
    QFETCH(int, messageId);
    using namespace GPSTest;
    RTCMStreamContent content;
    const auto frame = rtcmLegacyObservation(messageId, 17);
    content.record(rtcmLegacyObservation(messageId, 0), START);
    content.record(rtcmTruncatedPayload(frame, frame.size() - 7), START);
    QVERIFY(content.observed(START).isEmpty());
    content.record(frame, START);
    const auto system = messageId < 1009 ? GPSConstellation::GPS : GPSConstellation::GLONASS;
    QCOMPARE(content.observed(START), QList<Observed>({{system, 17}}));
}

void RTCMStreamContentTest::_repeatedObservations()
{
    using namespace GPSTest;
    using namespace std::chrono_literals;
    RTCMStreamContent content;
    const auto repeated = [&](qint64 now) { return content.repeatedObservations(GPSConstellation::GLONASS, now, 5s); };
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 1, .epochTime = 100, .moreMessages = true}), START);
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 2, .epochTime = 100}), START + 1);
    content.record(rtcmMsmFrame(1084, {.satelliteMask = 1, .epochTime = 200, .cellMask = 0}), START + 2);
    QVERIFY(!repeated(START + 2));
    content.record(rtcmMsmFrame(1084, 2, 300), START + 1000);
    QVERIFY(repeated(START + 1000));
    QVERIFY(!repeated(START + 6000));
    content.record(rtcmMsmFrame(1084, 2, 400), START + 6000);
    QVERIFY(!repeated(START + 6000));
    content.record(rtcmLegacyObservation(1012), START + 7000);
    QVERIFY(repeated(START + 7000));
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 1, .stationId = 2}), START + 8000);
    QVERIFY(!repeated(START + 8000));
    content.clear();
    content.record(rtcmLegacyObservation(1012), START + 9000);
    content.record(rtcmLegacyObservation(1012), START + 10000);
    QVERIFY(repeated(START + 10000));
}

void RTCMStreamContentTest::_repeatedMsm()
{
    using namespace GPSTest;
    using namespace std::chrono_literals;
    RTCMStreamContent content;
    const auto repeated = [&](uint8_t type, qint64 now) { return content.repeatedMsm(GPSConstellation::GPS, type, START + now, 5s); };
    content.record(rtcmMsmFrame(1074, {.satelliteMask = 1, .epochTime = 100, .moreMessages = true}), START);
    content.record(rtcmMsmFrame(1074, 2, 100), START + 1);
    content.record(rtcmMsmFrame(1074, {.satelliteMask = 1, .epochTime = 200, .cellMask = 0}), START + 2);
    content.record(rtcmMsmFrame(1084, 2, 200), START + 3);
    content.record(rtcmLegacyObservation(1004), START + 4);
    content.record(rtcmMsmFrame(1077, 2, 300), START + 5);
    QVERIFY(!repeated(4, 5));
    QVERIFY(!repeated(7, 5));
    content.record(rtcmMsmFrame(1074, 2, 400), START + 1000);
    QVERIFY(repeated(4, 1000));
    QVERIFY(!repeated(7, 1000));
    content.record(rtcmMsmFrame(1077, 2, 400), START + 1001);
    QVERIFY(repeated(7, 1001));
    content.record(rtcmMsmFrame(1074, 2, 400), START + 2000);
    QVERIFY(!repeated(4, 6000));
    QVERIFY(repeated(7, 6000));
    content.record(rtcmMsmFrame(1077, {.satelliteMask = 1, .epochTime = 500, .stationId = 2}), START + 6000);
    QVERIFY(!repeated(7, 6000));
}

void RTCMStreamContentTest::_stationHandover()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    const auto glonass = rtcmMsmFrame(1087, 5);
    const auto next = rtcmMsmFrame(1087, {.satelliteMask = 1, .stationId = 4095});
    const auto firstPosition = rtcmStation1005();
    const auto nextPosition = rtcmStation1006();
    const auto firstBiases = rtcmMessage(1230, 8);
    const auto nextBiases = rtcmBytes(QByteArray::fromHex("4cefff00"));
    const auto now = START + WINDOW;
    content.record(firstPosition, START);
    content.record(firstBiases, START);
    content.record(rtcmMsmFrame(1097, 6), now);
    content.record(glonass, now);
    QVERIFY(content.station());
    QVERIFY(!content.glonassWithoutBiases(now));

    // A single endpoint switches stations without the correction stream going stale.
    content.record(next, now + 1);
    QCOMPARE(content.observed(now + 1), QList<Observed>({{GPSConstellation::GLONASS, 1}}));
    QVERIFY(!content.station());
    QCOMPARE(content.problem(now + 1), Problem::NoStationPosition);
    QVERIFY(content.glonassWithoutBiases(now + 1));
    content.record(glonass, now);
    content.record(firstBiases, now + 2);
    content.record(firstPosition, now + 2);
    QVERIFY(!content.station());
    QVERIFY(content.glonassWithoutBiases(now + 2));
    content.record(nextPosition, now + 3);
    content.record(nextBiases, now + 3);
    QVERIFY(content.station() && content.station()->antennaHeightMeters);
    QVERIFY(!content.glonassWithoutBiases(now + 3));

    // Legacy observations can also follow metadata that arrived before the handover.
    content.record(rtcmLegacyObservation(1012), now + 4);
    QVERIFY(content.station() && !content.station()->antennaHeightMeters);
    QVERIFY(!content.glonassWithoutBiases(now + 4));
    QCOMPARE(content.observed(now + 4), QList<Observed>({{GPSConstellation::GLONASS, 1}}));
}

void RTCMStreamContentTest::_antennaHeightContinuity()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    const auto point = rtcmEquatorStation(0);
    content.record(rtcmEquatorStation(0, false, 15000), START);
    const auto reference = content.referenceRevision();
    content.record(point, START + WINDOW);
    content.record(rtcmEquatorStation(0, false, 20000), START + 1);
    QCOMPARE(content.referenceRevision(), reference);
    QCOMPARE(content.antennaHeightMeters(START + 2 * WINDOW - 1).value_or(-1), 1.5);
    QVERIFY(!content.antennaHeightMeters(START + 2 * WINDOW));

    const auto now = START + 2 * WINDOW;
    content.record(rtcmEquatorStation(0, false, 0), now);
    content.record(point, now + 1);
    QCOMPARE(content.antennaHeightMeters(now + 1).value_or(-1), 0.0);
    QCOMPARE(content.referenceRevision(), reference);
    content.record(rtcmEquatorStation(1), now + 2);
    QVERIFY(!content.antennaHeightMeters(now + 2));
    QVERIFY(content.referenceRevision() != reference);
}

void RTCMStreamContentTest::_stationMovement()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    content.record(rtcmEquatorStation(0), START);
    content.record(rtcmEquatorStation(9999), START + 1);
    QVERIFY(!content.positionChangeMeters(START + 1));
    content.record(rtcmEquatorStation(19999), START + 2);
    content.record(rtcmEquatorStation(19999), START + 3);
    QVERIFY(qAbs(content.positionChangeMeters(START + WINDOW + 1).value_or(-1) - 1.0) < 1e-8);
    QVERIFY(!content.positionChangeMeters(START + WINDOW + 2));

    content.record(rtcmEquatorStation(0), START + WINDOW + 3);
    QVERIFY(content.positionChangeMeters(START + WINDOW + 3));
    content.record(rtcmEquatorStation(0, true), START + WINDOW + 4);
    QVERIFY(!content.positionChangeMeters(START + WINDOW + 4));
    content.record(rtcmEquatorStation(50000, true), START + WINDOW + 5);
    QVERIFY(!content.positionChangeMeters(START + WINDOW + 5));
    content.record(rtcmEquatorStation(0), START + WINDOW + 6);
    QVERIFY(!content.positionChangeMeters(START + WINDOW + 6));
    content.record(rtcmEquatorStation(50000), START + 3 * WINDOW + 6);
    QVERIFY(!content.positionChangeMeters(START + 3 * WINDOW + 6));
}

void RTCMStreamContentTest::_gradualStationMovement()
{
    RTCMStreamContent content;
    qint64 now = START;
    for (const int offset : {0, 4000, -4000, 4000, 0, 5000}) {
        content.record(GPSTest::rtcmEquatorStation(offset), ++now);
        QVERIFY(!content.positionChangeMeters(now));
    }
    content.record(GPSTest::rtcmEquatorStation(10000), ++now);
    QVERIFY(qAbs(content.positionChangeMeters(now).value_or(-1) - 1.0) < 1e-8);
    now += WINDOW;
    content.record(GPSTest::rtcmEquatorStation(15000), now);
    QVERIFY(!content.positionChangeMeters(now));
    content.record(GPSTest::rtcmEquatorStation(20000), ++now);
    QVERIFY(qAbs(content.positionChangeMeters(now).value_or(-1) - 1.0) < 1e-8);

    now += 2 * WINDOW;
    content.record(GPSTest::rtcmEquatorStation(30000), now);
    content.record(GPSTest::rtcmEquatorStation(35000), ++now);
    QVERIFY(!content.positionChangeMeters(now));
}

void RTCMStreamContentTest::_horizontalStationMovement()
{
    RTCMStreamContent content;
    content.record(GPSTest::rtcmEquatorStation(0), START);
    // At the equator and prime meridian, +3 m in ECEF Y is east and +4 m in Z is north.
    content.record(GPSTest::rtcmEcefStation(63781370000LL, 30000, 40000), START + 1);
    QVERIFY(qAbs(content.positionChangeMeters(START + 1).value_or(-1) - 5.0) < 1e-8);
}

void RTCMStreamContentTest::_pendingStationMovement()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    content.record(rtcmMsmFrame(1077, 5), START);
    content.record(rtcmEquatorStation(0, false, 15000), START);
    const auto reference = content.referenceRevision();
    content.record(rtcmEquatorStation(0, false, 0, 4095), START + 1);
    content.record(rtcmEquatorStation(20000, false, 25000, 4095), START + 2);
    QCOMPARE(content.referenceRevision(), reference);
    QVERIFY(!content.positionChangeMeters(START + 2));
    QCOMPARE(content.antennaHeightMeters(START + 2).value_or(-1), 1.5);

    content.record(rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 4095}), START + 3);
    QVERIFY(content.referenceRevision() != reference);
    QCOMPARE(content.previousStationId(), 0);
    QCOMPARE(content.antennaHeightMeters(START + 3).value_or(-1), 2.5);
    QVERIFY(qAbs(content.positionChangeMeters(START + 3).value_or(-1) - 2.0) < 1e-8);
}

void RTCMStreamContentTest::_interleavedStations()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    const auto now = START + WINDOW;
    content.record(rtcmStation1005(), START);
    content.record(rtcmMsmFrame(1077, 9), now);
    content.record(rtcmStation1006(), now + 3);
    content.record(rtcmBytes(QByteArray::fromHex("4ce12300")), now + 2);
    content.record(rtcmBytes(QByteArray::fromHex("4cefff00")), now + 4);
    content.record(rtcmBytes(QByteArray::fromHex("4ce12300")), now + 5);
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 1, .stationId = 4095}), now + 6);
    QVERIFY(content.station() && content.station()->antennaHeightMeters);
    QVERIFY(!content.glonassWithoutBiases(now + 6));
    QCOMPARE(content.problem(now + 6), Problem::None);

    // Releasing a pending station must not leave an empty slot that hides the real station zero.
    content.record(rtcmBytes(QByteArray::fromHex("4ce45600")), now + 7);
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 1, .stationId = 0x123}), now + 8);
    content.record(rtcmStation1005(), now + 9);
    content.record(rtcmBytes(QByteArray::fromHex("4ce78900")), now + 1);
    content.record(rtcmMsmFrame(1087, {.satelliteMask = 1, .stationId = 0x456}), now + 10);
    QVERIFY(!content.glonassWithoutBiases(now + 10));
    content.record(rtcmMsmFrame(1077, 2), now + 11);
    QVERIFY(content.station() && !content.station()->antennaHeightMeters);
    QCOMPARE(content.problem(now + 11), Problem::None);
}

void RTCMStreamContentTest::_lateObservationAfterHandover()
{
    using namespace GPSTest;
    RTCMStreamContent content;
    content.record(rtcmMsmFrame(1077, 9), START);
    recordEachSecond(content, {STATION_FRAME}, 30);
    const auto now = START + WINDOW;
    content.record(rtcmStation1006(), now);
    QVERIFY(content.station() && content.station()->antennaHeightMeters);

    // An older observation dequeued after the new position cannot switch us back.
    content.record(rtcmMsmFrame(1077, 9), now - 1);
    QVERIFY(content.station() && content.station()->antennaHeightMeters);
    QVERIFY(content.observed(now).isEmpty());
    content.record(rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 4095}), now + 1);
    QCOMPARE(content.problem(now + 1), Problem::None);
    QCOMPARE(content.observed(now + 1), QList<Observed>({{GPSConstellation::GPS, 1}}));

    // A genuinely newer observation can still select a different station.
    content.record(rtcmLegacyObservation(1004), now + 2);
    QCOMPARE(content.problem(now + 2), Problem::NoStationPosition);
}

void RTCMStreamContentTest::_problem_data()
{
    QTest::addColumn<QList<QByteArray>>("everySecond");
    QTest::addColumn<Problem>("problem");

    const QByteArray gps = GPSTest::rtcmMsmFrame(1077, 9);
    QTest::newRow("observations-and-station") << QList<QByteArray>{gps, STATION_FRAME} << Problem::None;
    QTest::newRow("older-observations-and-station") << QList<QByteArray>{GPSTest::rtcmLegacyObservation(1004), STATION_FRAME} << Problem::None;
    QTest::newRow("station-only") << QList<QByteArray>{STATION_FRAME} << Problem::NoObservations;
    // Ephemerides, a receiver description and proprietary messages are no observations.
    QTest::newRow("no-observation-messages") << QList<QByteArray>{GPSTest::rtcmMessage(1019, 59), GPSTest::rtcmMessage(1033, 20), GPSTest::rtcmMessage(4072, 20), STATION_FRAME}
                                             << Problem::NoObservations;
    QTest::newRow("observations-without-satellites") << QList<QByteArray>{GPSTest::rtcmMsmFrame(1077, 0), STATION_FRAME} << Problem::NoObservations;
    QTest::newRow("masks-only") << QList<QByteArray>{GPSTest::rtcmTruncatedPayload(gps, 23), STATION_FRAME} << Problem::NoObservations;
    QTest::newRow("observations-only") << QList<QByteArray>{gps} << Problem::NoStationPosition;
    QTest::newRow("unset-station") << QList<QByteArray>{gps, unsetStationFrame()} << Problem::NoStationPosition;
}

void RTCMStreamContentTest::_problem()
{
    QFETCH(QList<QByteArray>, everySecond);
    QFETCH(Problem, problem);
    RTCMStreamContent content;
    QCOMPARE(content.problem(START), Problem::None);
    recordEachSecond(content, everySecond, 31);
    // A stream is given the window to send everything.
    QCOMPARE(content.problem(START + WINDOW - 1), Problem::None);
    QCOMPARE(content.problem(START + WINDOW), problem);

    // Whatever it lacked, a stream whose observations stop while its station messages go on has none after the
    // window.
    recordEachSecond(content, {STATION_FRAME}, 31, START + WINDOW + 1000);
    QCOMPARE(content.problem(START + 2 * WINDOW + 1000), Problem::NoObservations);
}

void RTCMStreamContentTest::_glonassWithoutBiases_data()
{
    QTest::addColumn<QList<QByteArray>>("everySecond");
    QTest::addColumn<bool>("withoutBiases");

    const QByteArray gps = GPSTest::rtcmMsmFrame(1077, 9);
    const QByteArray glonass = GPSTest::rtcmMsmFrame(1087, 6);
    const QByteArray biases = GPSTest::rtcmMessage(1230, 8);
    QTest::newRow("glonass") << QList<QByteArray>{gps, glonass, STATION_FRAME} << true;
    QTest::newRow("older-glonass") << QList<QByteArray>{GPSTest::rtcmLegacyObservation(1012), STATION_FRAME} << true;
    QTest::newRow("glonass-with-biases") << QList<QByteArray>{gps, glonass, biases, STATION_FRAME} << false;
    const auto biasCase = [&](const char* name, const char* payload, bool warning) {
        QTest::newRow(name) << QList<QByteArray>{gps, glonass, STATION_FRAME, GPSTest::rtcmBytes(QByteArray::fromHex(payload))} << warning;
    };
    biasCase("recorded-empty-mask", "4ce00080", false);
    biasCase("missing-mask", "4ce000", true);
    biasCase("missing-single-bias", "4ce00088", true);
    biasCase("single-bias", "4ce000880001", false);
    biasCase("sparse-mask", "4ce0008900010002", false);
    biasCase("missing-all-four-biases", "4ce0008f", true);
    biasCase("short-last-bias", "4ce0008f00010002000300", true);
    biasCase("all-four-biases", "4ce0008f0001000200030004", false);
    QTest::newRow("no-glonass") << QList<QByteArray>{gps, STATION_FRAME} << false;
}

void RTCMStreamContentTest::_glonassWithoutBiases()
{
    QFETCH(QList<QByteArray>, everySecond);
    QFETCH(bool, withoutBiases);
    RTCMStreamContent content;
    recordEachSecond(content, everySecond, 31);
    // The biases come less often than the observations, so the stream is given the window to send them.
    QVERIFY(!content.glonassWithoutBiases(START + WINDOW - 1));
    QCOMPARE(content.glonassWithoutBiases(START + WINDOW), withoutBiases);
}

void RTCMStreamContentTest::_clearStartsAgain()
{
    RTCMStreamContent content;
    content.record(GPSTest::rtcmStation1006(), START);
    recordEachSecond(content, {GPSTest::rtcmMsmFrame(1087, 6)}, 31);
    QCOMPARE(content.problem(START + WINDOW), Problem::NoStationPosition);
    QVERIFY(content.glonassWithoutBiases(START + WINDOW));

    const auto now = START + WINDOW;
    content.record(GPSTest::rtcmEquatorStation(0), now);
    content.record(GPSTest::rtcmEquatorStation(20000, false, 10000), now);
    content.record(GPSTest::rtcmStation1006(), now);
    QCOMPARE(content.previousStationId(), 4095);
    QVERIFY(content.positionChangeMeters(now) && content.antennaHeightMeters(now));
    const auto revision = content.referenceRevision();
    content.clear();
    QVERIFY(content.referenceRevision() != revision);
    QCOMPARE(content.stationId(), -1);
    QCOMPARE(content.previousStationId(), -1);
    QVERIFY(!content.station() && !content.positionChangeMeters(now) && !content.antennaHeightMeters(now));
    QVERIFY(content.observed(now).isEmpty());
    QVERIFY(!content.glonassWithoutBiases(now));
    content.record(GPSTest::rtcmMsmFrame(1077, {.satelliteMask = 1, .stationId = 4095}), now);
    QVERIFY(!content.station());
    // The window of the next stream starts with its first frame.
    content.record(STATION_FRAME, now);
    QCOMPARE(content.problem(START + 2 * WINDOW - 1), Problem::None);
    QCOMPARE(content.problem(START + 2 * WINDOW), Problem::NoObservations);
}

UT_REGISTER_TEST_LIGHTWEIGHT(RTCMStreamContentTest, TestLabel::Unit)
