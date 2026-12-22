#include "RTCMMAVLinkTest.h"

#include <algorithm>
#include <chrono>

#include <QtCore/QtMath>

#include "Corrections/Support/ScriptedCorrectionLink.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTCMMAVLink.h"

using namespace std::chrono_literals;

namespace {

uint8_t sequenceId(uint8_t flags)
{
    return (flags >> 3) & 0x1FU;
}

}  // namespace

void RTCMMAVLinkTest::_testOutputFanout()
{
    RTCMMAVLink sender;
    const auto bytes = QByteArray(360, 'R');
    sender.submitToOutputs(bytes, 0ms);
    QCOMPARE(sender.totalBytesSubmitted(), 0ULL);
    GPSTest::ScriptedCorrectionLink first{.vehicles = {{1, true}, {2, false}}};
    GPSTest::ScriptedCorrectionLink second{.vehicles = {{3, true}}};
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{first.output(), second.output()}; });
    const auto submitted = sender.submitToOutputs(bytes, 0ms);
    QCOMPARE(submitted.complete, 2ULL);
    QCOMPARE(submitted.incomplete, 0ULL);
    // Two fragments and the zero-length terminator to each output.
    QCOMPARE(first.attempts.size(), 3);
    QCOMPARE(second.attempts.size(), 3);
    QVERIFY(first.attempts.last().data.isEmpty());
    QVERIFY(second.attempts.last().data.isEmpty());
    QCOMPARE(submitted.vehicles, first.vehicles + second.vehicles);
    QCOMPARE(sender.totalBytesSubmitted(), 720ULL);
}

void RTCMMAVLinkTest::_testPartialOutput_data()
{
    QTest::addColumn<int>("rejectAt");
    QTest::addColumn<quint64>("queuedBytes");
    QTest::newRow("unavailable-before-first-packet") << 1 << quint64(0);
    QTest::newRow("disappears-after-first-packet") << 2 << quint64(180);
    QTest::newRow("terminator-not-admitted") << 3 << quint64(360);
}

void RTCMMAVLinkTest::_testPartialOutput()
{
    QFETCH(int, rejectAt);
    QFETCH(quint64, queuedBytes);
    RTCMMAVLink sender;
    GPSTest::ScriptedCorrectionLink link{.vehicles = {{1, true}}, .rejectAt = rejectAt};
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{link.output()}; });
    const auto submitted = sender.submitToOutputs(QByteArray(360, 'R'), 0ms);
    QCOMPARE(submitted.complete, 0ULL);
    QCOMPARE(submitted.incomplete, 1ULL);
    QCOMPARE(submitted.bytes, queuedBytes);
    // The output gets no further packet of the frame once it refuses one.
    QCOMPARE(link.attempts.size(), rejectAt);
    QVERIFY(submitted.vehicles.isEmpty());
    QCOMPARE(sender.totalBytesSubmitted(), queuedBytes);
}

void RTCMMAVLinkTest::_testEmpty()
{
    RTCMMAVLink sender;
    int calls = 0;
    sender.setOutputProvider([&]() {
        ++calls;
        return QList<RTCMMAVLink::Output>();
    });
    sender.submitToOutputs({}, 0ms);
    QCOMPARE(calls, 0);
    QCOMPARE(sender.totalBytesSubmitted(), 0ULL);
}

void RTCMMAVLinkTest::_testSequenceAdvances()
{
    RTCMMAVLink sender;
    GPSTest::ScriptedCorrectionLink first;
    GPSTest::ScriptedCorrectionLink second;
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{first.output(), second.output()}; });
    const auto bytes = QByteArray(360, 'R');
    for (int index = 0; index < 33; ++index) {
        sender.submitToOutputs(bytes, 0ms);
        QCOMPARE(sender.totalBytesSubmitted(), quint64((index + 1) * 2 * bytes.size()));
        QCOMPARE(first.attempts.size(), 3);
        QCOMPARE(second.attempts.size(), 3);
        for (int packet = 0; packet < 3; ++packet) {
            QCOMPARE(sequenceId(first.attempts[packet].flags), uint8_t(index & 31));
            QCOMPARE(first.attempts[packet].flags, second.attempts[packet].flags);
        }
        first.attempts.clear();
        second.attempts.clear();
    }
}

void RTCMMAVLinkTest::_testSlowLinkSkipsEpochs_data()
{
    QTest::addColumn<int>("neededPercent");
    QTest::addColumn<int>("epochsSent");
    // Epochs of a stream that fits are never skipped, even when they arrive late or early.
    QTest::newRow("fits") << 100 << 20;
    // The base position of skipped epochs takes some of the capacity too.
    QTest::newRow("twice-the-capacity") << 200 << 9;
    QTest::newRow("four-times-the-capacity") << 400 << 3;
}

void RTCMMAVLinkTest::_testSlowLinkSkipsEpochs()
{
    QFETCH(int, neededPercent);
    QFETCH(int, epochsSent);
    constexpr auto INTERVAL = 500ms;
    constexpr int EPOCHS = 20;
    const auto epoch = [](uint32_t index) {
        return QList<QByteArray>{GPSTest::rtcmStation1005(), GPSTest::rtcmMsmFrame(1077, 4, index), GPSTest::rtcmMsmFrame(1087, 4, index + 1000)};
    };
    qsizetype epochBytes = 0;
    for (const auto& frame : epoch(0)) {
        QVERIFY(frame.size() < RTCMMAVLinkPacket::kFragmentLen);
        epochBytes += frame.size() + 14;
    }
    const auto neededBaud = static_cast<double>(epochBytes * RTCMLinkLimiter::LINE_BITS_PER_BYTE) / std::chrono::duration<double>(INTERVAL).count();
    GPSTest::ScriptedCorrectionLink slow{.vehicles = {{1, true}}, .baud = qCeil(neededBaud * 100 / neededPercent * 100 / RTCMLinkLimiter::CAPACITY_PERCENT)};
    GPSTest::ScriptedCorrectionLink network{.vehicles = {{2, true}}};
    RTCMMAVLink sender;
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{slow.output(), network.output()}; });

    int complete = 0;
    for (int index = 0; index < EPOCHS; ++index) {
        slow.attempts.clear();
        const auto jitter = index % 2 ? 150ms : 0ms;
        for (const auto& frame : epoch(index)) {
            const auto submitted = sender.submitToOutputs(frame, index * INTERVAL + jitter);
            QCOMPARE(submitted.incomplete, 0ULL);
            QCOMPARE(submitted.vehicles.contains(slow.vehicles.first()), submitted.complete == 2);
        }
        // The base position always goes out, and the observations of an epoch together or not at all.
        QVERIFY(slow.attempts.size() == 1 || slow.attempts.size() == 3);
        QCOMPARE(slow.attempts.first().data, epoch(index).first());
        complete += slow.attempts.size() == 3;
    }
    QCOMPARE(network.attempts.size(), 3 * EPOCHS);
    QCOMPARE(complete, epochsSent);
}

void RTCMMAVLinkTest::_testSlowLinkBoundsOversizedEpoch()
{
    // Without a new epoch there is no point at which to skip, so only the queue limit holds the stream back.
    GPSTest::ScriptedCorrectionLink link{.baud = 1200};
    RTCMMAVLink sender;
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{link.output()}; });
    const auto frame = GPSTest::rtcmMsmFrame(1077, 4, 0);
    constexpr int FRAMES = 100;
    for (int index = 0; index < FRAMES; ++index) {
        (void) sender.submitToOutputs(frame, 0ms);
    }
    const auto sent = link.attempts.size();
    const auto lineTime = std::chrono::duration<double>(static_cast<double>(sent * (frame.size() + 14) * RTCMLinkLimiter::LINE_BITS_PER_BYTE) / link.baud);
    QVERIFY(sent > 1);
    QVERIFY2(lineTime < 3s, qPrintable(QString::number(lineTime.count())));

    (void) sender.submitToOutputs(frame, 10s);
    QCOMPARE(link.attempts.size(), sent + 1);
}

UT_REGISTER_TEST_LIGHTWEIGHT(RTCMMAVLinkTest, TestLabel::Unit)
