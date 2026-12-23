#include "RtpFrameAssemblerTest.h"

#include <chrono>
#include <random>

#include <QtCore/QtEndian>

#include "DamagedStream.h"
#include "RtpFrameAssembler.h"

using namespace std::chrono_literals;

namespace {

constexpr quint32 kFrameTicks = 3000;

const QByteArray kStart("\0\0\0\1", 4);
// The first and another slice of a picture: the bit after the NAL unit's header tells them apart.
const QByteArray kH264First("\x41\x9A first", 8);
const QByteArray kH264Other("\x41\x1A other", 8);
const QByteArray kH264Sps("\x67 sps", 5);
const QByteArray kH264Pps("\x68 pps", 5);
const QByteArray kH265First("\x02\x01\x9A first", 9);
const QByteArray kH265Vps("\x40\x01 vps", 6);

RtpFrameAssembler::TimePoint at(int ms)
{
    return RtpFrameAssembler::TimePoint(std::chrono::milliseconds(ms));
}

/// The packets of a stream, whose sequence numbers and timestamps wrap around as it goes.
struct Sender
{
    quint16 sequence = 65530;
    quint32 timestamp = 0xFFFFFFFFU - (2 * kFrameTicks);
    quint32 source = 7;

    QByteArray packet(const QByteArray& payload, bool marker = false)
    {
        QByteArray packet(12, '\0');
        packet[0] = static_cast<char>(0x80);
        packet[1] = static_cast<char>((marker ? 0x80 : 0) | RtpFrameAssembler::kPayloadType);
        qToBigEndian(sequence++, packet.data() + 2);
        qToBigEndian(timestamp, packet.data() + 4);
        qToBigEndian(source, packet.data() + 8);
        return packet + payload;
    }

    void nextFrame() { timestamp += kFrameTicks; }
};

/// @p unit in fragments of @p size bytes, as FU-A (H.264) or FU (H.265) payloads.
QList<QByteArray> fragments(const QByteArray& unit, bool h265, qsizetype size)
{
    const auto first = static_cast<quint8>(unit.at(0));
    const quint8 type = h265 ? ((first >> 1) & 0x3F) : (first & 0x1F);
    QByteArray header;
    if (h265) {
        header = QByteArray(1, static_cast<char>((first & 0x81) | (49 << 1))) + unit.at(1);
    } else {
        header = QByteArray(1, static_cast<char>((first & 0xE0) | 28));
    }
    QList<QByteArray> payloads;
    for (qsizetype start = header.size(); start < unit.size(); start += size) {
        const quint8 ends = (payloads.isEmpty() ? 0x80 : 0) | (((start + size) >= unit.size()) ? 0x40 : 0);
        payloads.append(header + static_cast<char>(ends | type) + unit.mid(start, size));
    }
    return payloads;
}

/// @p units in one STAP-A (H.264) or AP (H.265) payload.
QByteArray aggregate(const QList<QByteArray>& units, bool h265)
{
    QByteArray payload = h265 ? QByteArray("\x60\x01", 2) : QByteArray("\x18", 1);
    for (const QByteArray& unit : units) {
        payload += static_cast<char>(unit.size() >> 8);
        payload += static_cast<char>(unit.size() & 0xFF);
        payload += unit;
    }
    return payload;
}

/// Sends @p count frames of one packet that ends with the marker, after which it is heeded.
void sendMarkedFrames(RtpFrameAssembler& frames, Sender& sender, int count = RtpFrameAssembler::kMarkedFrames + 1)
{
    for (int i = 0; i < count; ++i) {
        frames.push(sender.packet(kH264First, true), at(0));
        sender.nextFrame();
    }
    while (frames.takeFrame()) {
    }
}

QList<QByteArray> takeAll(RtpFrameAssembler& frames)
{
    QList<QByteArray> taken;
    while (const std::optional<RtpFrameAssembler::Frame> frame = frames.takeFrame()) {
        taken.append(frame->data);
    }
    return taken;
}

}  // namespace

void RtpFrameAssemblerTest::_testFramesEndAtMarker_data()
{
    QTest::addColumn<bool>("h265");
    QTest::addColumn<QList<QByteArray>>("payloads");
    QTest::addColumn<QByteArray>("frame");

    QTest::newRow("h264, slices") << false << QList<QByteArray>{kH264First, kH264Other} << (kStart + kH264First + kStart + kH264Other);
    QTest::newRow("h264, fragments") << false << fragments(kH264First, false, 3) << (kStart + kH264First);
    QTest::newRow("h264, aggregated") << false << QList<QByteArray>{aggregate({kH264Sps, kH264Pps}, false), kH264First}
                                      << (kStart + kH264Sps + kStart + kH264Pps + kStart + kH264First);
    QTest::newRow("h265, fragments") << true << fragments(kH265First, true, 3) << (kStart + kH265First);
    QTest::newRow("h265, aggregated") << true << QList<QByteArray>{aggregate({kH265Vps, kH265First}, true)} << (kStart + kH265Vps + kStart + kH265First);
}

void RtpFrameAssemblerTest::_testFramesEndAtMarker()
{
    QFETCH(bool, h265);
    QFETCH(QList<QByteArray>, payloads);
    QFETCH(QByteArray, frame);

    RtpFrameAssembler frames(h265, 0ms);
    Sender sender;
    int taken = 0;
    // Until the markers are known to be right, a frame comes out with the first packet of the next one.
    for (int sent = 0; sent < (RtpFrameAssembler::kMarkedFrames + 5); ++sent) {
        for (const QByteArray& payload : std::as_const(payloads)) {
            frames.push(sender.packet(payload, &payload == &payloads.constLast()), at(sent * 100));
            while (const std::optional<RtpFrameAssembler::Frame> given = frames.takeFrame()) {
                QCOMPARE(given->data, frame);
                QCOMPARE(given->timestamp, qint64{taken} * kFrameTicks);
                QCOMPARE(given->start, at(taken * 100));
                ++taken;
            }
        }
        QCOMPARE(taken, sent + ((sent < RtpFrameAssembler::kMarkedFrames) ? 0 : 1));
        sender.nextFrame();
    }
}

void RtpFrameAssemblerTest::_testWrongMarkersDontEndFrames_data()
{
    QTest::addColumn<bool>("firstMarked");
    QTest::addColumn<bool>("lastMarked");
    QTest::addColumn<bool>("timestamps");

    QTest::newRow("no markers") << false << false << true;
    QTest::newRow("a marker at every slice") << true << true << true;
    QTest::newRow("a marker at the first slice") << true << false << true;
    // Then only the first slices tell the frames apart.
    QTest::newRow("no markers, one timestamp") << false << false << false;
}

void RtpFrameAssemblerTest::_testWrongMarkersDontEndFrames()
{
    QFETCH(bool, firstMarked);
    QFETCH(bool, lastMarked);
    QFETCH(bool, timestamps);

    RtpFrameAssembler frames(false, 0ms);
    Sender sender;
    // Also once right ones were heeded: that costs the frame they first go wrong in.
    if (timestamps) {
        sendMarkedFrames(frames, sender);
        frames.push(sender.packet(kH264First, firstMarked), at(0));
        frames.push(sender.packet(kH264Other, lastMarked), at(0));
        sender.nextFrame();
        frames.push(sender.packet(kH264First, firstMarked), at(0));
        frames.push(sender.packet(kH264Other, lastMarked), at(0));
        sender.nextFrame();
        (void) takeAll(frames);
    }
    const int before = timestamps ? 1 : 0;
    constexpr int kFrames = 2 * RtpFrameAssembler::kMarkedFrames;
    QList<QByteArray> taken;
    for (int i = 0; i < kFrames; ++i) {
        frames.push(sender.packet(kH264First, firstMarked), at(0));
        frames.push(sender.packet(kH264Other, lastMarked), at(0));
        taken += takeAll(frames);
        if (timestamps) {
            sender.nextFrame();
        }
    }
    QCOMPARE(taken, QList<QByteArray>(kFrames - 1 + before, kStart + kH264First + kStart + kH264Other));
}

void RtpFrameAssemblerTest::_testPacketsOutOfOrder_data()
{
    QTest::addColumn<int>("waitMs");
    QTest::addColumn<QByteArray>("frame");

    QTest::newRow("waited for") << 80 << (kStart + kH264First + kStart + kH264Other + kStart + kH264Other);
    // The frame goes on without the packet that comes late.
    QTest::newRow("not waited for") << 0 << (kStart + kH264First + kStart + kH264Other);
}

void RtpFrameAssemblerTest::_testPacketsOutOfOrder()
{
    QFETCH(int, waitMs);
    QFETCH(QByteArray, frame);

    RtpFrameAssembler frames(false, std::chrono::milliseconds(waitMs));
    Sender sender;
    sendMarkedFrames(frames, sender);
    const QByteArray first = sender.packet(kH264First);
    const QByteArray second = sender.packet(kH264Other);
    const QByteArray last = sender.packet(kH264Other, true);
    frames.push(first, at(0));
    frames.push(last, at(1));
    QCOMPARE(frames.deadline(), (waitMs > 0) ? std::optional(at(1 + waitMs)) : std::nullopt);
    frames.push(second, at(2));
    // A packet that comes twice changes nothing.
    frames.push(second, at(3));
    QCOMPARE(takeAll(frames), QList<QByteArray>{frame});
    QVERIFY(!frames.deadline());
    // One that comes too late is as good as lost.
    QCOMPARE(frames.packetsLost(), quint64((waitMs > 0) ? 0 : 1));
}

void RtpFrameAssemblerTest::_testLostPackets_data()
{
    QTest::addColumn<int>("lost");
    QTest::addColumn<QByteArray>("frame");

    const QByteArray whole = kStart + kH264First;
    // The bytes from the lost fragment on are no use to a decoder, nor is a fragment without its NAL unit's start.
    QTest::newRow("first fragment") << 0 << QByteArray();
    QTest::newRow("middle fragment") << 1 << whole.first(kStart.size() + 1 + 3);
    // The marker is lost with it.
    QTest::newRow("last fragment") << 2 << whole.first(kStart.size() + 1 + 6);
}

void RtpFrameAssemblerTest::_testLostPackets()
{
    QFETCH(int, lost);
    QFETCH(QByteArray, frame);

    RtpFrameAssembler frames(false, 80ms);
    Sender sender;
    sendMarkedFrames(frames, sender);
    const QList<QByteArray> parts = fragments(kH264First, false, 3);
    QCOMPARE(parts.size(), 3);
    for (int i = 0; i < parts.size(); ++i) {
        const QByteArray packet = sender.packet(parts.at(i), i == (parts.size() - 1));
        if (i != lost) {
            frames.push(packet, at(0));
        }
    }
    sender.nextFrame();
    frames.push(sender.packet(kH264First, true), at(10));

    // Nothing comes out ahead of the missing packet until it has been waited for.
    frames.giveUpWaiting(at(79));
    QVERIFY(takeAll(frames).isEmpty());
    frames.giveUpWaiting(at(90));
    QList<QByteArray> expected{kStart + kH264First};
    if (!frame.isEmpty()) {
        expected.prepend(frame);
    }
    QCOMPARE(takeAll(frames), expected);
    QVERIFY(!frames.deadline());
    QCOMPARE(frames.packetsLost(), quint64(1));
    // The marked frames' packets, those of the frame that lost one, and the last.
    QCOMPARE(frames.packetsReceived(), quint64(RtpFrameAssembler::kMarkedFrames + 1 + 2 + 1));
}

void RtpFrameAssemblerTest::_testParameterSetsGoWithNextFrame()
{
    RtpFrameAssembler frames(false, 0ms);
    Sender sender;
    sendMarkedFrames(frames, sender);
    // Under a timestamp of their own, each with a marker: a decoder and a recording need them with the keyframe.
    frames.push(sender.packet(kH264Sps, true), at(0));
    frames.push(sender.packet(kH264Pps, true), at(0));
    sender.nextFrame();
    frames.push(sender.packet(kH264First, true), at(0));
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264Sps + kStart + kH264Pps + kStart + kH264First});
}

void RtpFrameAssemblerTest::_testSenderStartsOver()
{
    RtpFrameAssembler frames(false, 80ms);
    Sender sender;
    frames.push(sender.packet(kH264First, true), at(0));
    // Another sender's sequence numbers say nothing about lost packets, nor do those of one that kept its name, once
    // they are far off: none is waited for. Its first packet, which may have been a stray one, isn't lost either.
    Sender restarted{.sequence = static_cast<quint16>(sender.sequence + 5), .timestamp = 1, .source = 8};
    frames.push(restarted.packet(kH264First), at(0));
    frames.push(restarted.packet(kH264Other, true), at(0));
    QVERIFY(!frames.deadline());
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264First});
    restarted.nextFrame();
    restarted.sequence -= 20000;
    frames.push(restarted.packet(kH264First), at(0));
    frames.push(restarted.packet(kH264Other, true), at(0));
    QVERIFY(!frames.deadline());
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264First + kStart + kH264Other});
    restarted.nextFrame();
    frames.push(restarted.packet(kH264First, true), at(0));
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264First + kStart + kH264Other});
    QCOMPARE(frames.packetsLost(), quint64(0));
}

void RtpFrameAssemblerTest::_testStrayPacketsChangeNothing_data()
{
    QTest::addColumn<quint32>("source");
    QTest::addColumn<int>("ahead");

    const quint32 own = Sender().source;
    QTest::newRow("another sender's") << (own + 1) << 0;
    QTest::newRow("far ahead") << own << 20000;
    QTest::newRow("far behind") << own << -20000;
}

void RtpFrameAssemblerTest::_testStrayPacketsChangeNothing()
{
    QFETCH(quint32, source);
    QFETCH(int, ahead);

    RtpFrameAssembler frames(false, 80ms);
    Sender sender;
    sendMarkedFrames(frames, sender);
    const quint64 received = frames.packetsReceived();
    Sender stray{.sequence = static_cast<quint16>(sender.sequence + ahead), .timestamp = 1, .source = source};
    // One that is alone isn't a sender that started over, not even amid a frame.
    frames.push(sender.packet(kH264First), at(0));
    frames.push(stray.packet(kH264First, true), at(0));
    frames.push(sender.packet(kH264Other, true), at(0));
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264First + kStart + kH264Other});
    QVERIFY(!frames.deadline());
    QCOMPARE(frames.packetsReceived(), received + 2);
    QCOMPARE(frames.packetsLost(), quint64(0));
}

void RtpFrameAssemblerTest::_testSkipsWhatIsNoRtpOfTheStream()
{
    RtpFrameAssembler frames(false, 80ms);
    Sender sender;
    sendMarkedFrames(frames, sender);

    // RTCP, another payload type, another version, a header cut short, an extension and padding beyond the packet.
    QByteArray foreign = Sender().packet(kH264First, true);
    for (const auto& [index, value] : {std::pair{1, 200}, {1, 97}, {0, 0x40}, {0, 0x8F}, {0, 0x90}, {0, 0xA0}}) {
        QByteArray changed = foreign;
        changed[index] = static_cast<char>(value);
        frames.push(changed, at(0));
    }
    frames.push(foreign.first(11), at(0));
    frames.push({}, at(0));
    QVERIFY(takeAll(frames).isEmpty());
    QVERIFY(!frames.deadline());

    // Contributing sources, an extension and padding are no part of the frame.
    QByteArray dressed = sender.packet(QByteArray(4, 'c') + QByteArray("\xBE\xDE\0\1ext.", 8) + kH264First + QByteArray("\0\0\3", 3), true);
    dressed[0] = static_cast<char>(0xB1);
    frames.push(dressed, at(0));
    QCOMPARE(takeAll(frames), QList<QByteArray>{kStart + kH264First});
}

void RtpFrameAssemblerTest::_testDamagedPackets_data()
{
    QTest::addColumn<bool>("h265");

    QTest::newRow("h264") << false;
    QTest::newRow("h265") << true;
}

void RtpFrameAssemblerTest::_testDamagedPackets()
{
    QFETCH(bool, h265);

    const QByteArray slice = h265 ? kH265First : kH264First;
    const QList<QByteArray> payloads = fragments(slice, h265, 3) + QList<QByteArray>{slice, aggregate({h265 ? kH265Vps : kH264Sps, slice}, h265)};
    std::mt19937 random(1);
    RtpFrameAssembler frames(h265, 20ms);
    Sender sender;
    for (int ms = 0; ms < 20000; ++ms) {
        QByteArray packet = sender.packet(payloads.at(static_cast<qsizetype>(random() % static_cast<size_t>(payloads.size()))), (random() % 3) == 0);
        if ((random() % 3) == 0) {
            sender.nextFrame();
        }
        if ((random() % 3) == 0) {
            packet = damaged(packet, random);
        }
        frames.push(packet, at(ms));
        frames.giveUpWaiting(at(ms));
        for (const QByteArray& frame : takeAll(frames)) {
            QVERIFY2(frame.startsWith(kStart), frame.toHex().constData());
        }
    }

    // None of it stays behind when a sender starts over.
    Sender restarted{.source = 8};
    const auto sendFrames = [&] {
        for (int i = 0; i < 2; ++i) {
            frames.push(restarted.packet(slice, true), at(20000));
            restarted.nextFrame();
        }
    };
    sendFrames();
    (void) takeAll(frames);
    sendFrames();
    QCOMPARE(takeAll(frames), (QList<QByteArray>{kStart + slice, kStart + slice}));
}

UT_REGISTER_TEST_LIGHTWEIGHT(RtpFrameAssemblerTest)
