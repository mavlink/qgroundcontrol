#include "FFmpegDecodeQueueTest.h"

#include <chrono>
#include <future>

#include "FFmpegDecodeQueue.h"

extern "C" {
#include <libavcodec/packet.h>
}

using namespace std::chrono_literals;

namespace {

/// Pushes one packet per character of @p packets, 100 ms apart from @p startMs on: 'K' is a keyframe. A packet's pts
/// is its arrival in ms.
void push(FFmpegDecodeQueue& queue, const char* packets, int startMs = 0)
{
    for (int ms = startMs; *packets != '\0'; ++packets, ms += 100) {
        const FFmpegPointers::Packet packet(av_packet_alloc());
        QCOMPARE(av_new_packet(packet.get(), 1), 0);
        packet->data[0] = 0;
        packet->pts = ms;
        packet->flags = (*packets == 'K') ? AV_PKT_FLAG_KEY : 0;
        queue.push(*packet, FFmpegDecodeQueue::TimePoint(std::chrono::milliseconds(ms)));
    }
}

/// Pops @p count packets: their arrivals in ms, one after a gap marked with '|'.
QString popAll(FFmpegDecodeQueue& queue, int count)
{
    QString popped;
    for (int i = 0; i < count; ++i) {
        const std::optional<FFmpegDecodeQueue::Entry> entry = queue.pop();
        if (!entry) {
            return popped + QStringLiteral(" closed");
        }
        popped += QStringLiteral("%1%2 ").arg(entry->afterGap ? QStringLiteral("|") : QString()).arg(entry->packet->pts);
    }
    return popped.trimmed();
}

}  // namespace

void FFmpegDecodeQueueTest::_testStartsAtKeyframe()
{
    FFmpegDecodeQueue queue;
    push(queue, "ppKpKp");
    QCOMPARE(popAll(queue, 4), QStringLiteral("|200 300 400 500"));
    QCOMPARE(queue.skipped(), 0U);
}

void FFmpegDecodeQueueTest::_testLateDecoderSkipsToKeyframe_data()
{
    QTest::addColumn<QByteArray>("packets");
    QTest::addColumn<int>("count");
    QTest::addColumn<QString>("popped");
    QTest::addColumn<int>("skipped");

    // The first packet has waited 1 s when the eleventh arrives, and more than that at the twelfth.
    QTest::newRow("within the delay") << QByteArray("KpppppppppK") << 11 << QStringLiteral("|0 100 200 300 400 500 600 700 800 900 1000") << 0;
    QTest::newRow("newest keyframe queued") << QByteArray("KppKppKppppp") << 6 << QStringLiteral("|600 700 800 900 1000 1100") << 6;
    QTest::newRow("only the oldest is one") << QByteArray("KppppppppppppKp") << 2 << QStringLiteral("|1300 1400") << 13;
    QTest::newRow("the arriving one") << QByteArray("KppppppppppK") << 1 << QStringLiteral("|1100") << 11;
}

void FFmpegDecodeQueueTest::_testLateDecoderSkipsToKeyframe()
{
    QFETCH(QByteArray, packets);
    QFETCH(int, count);
    QFETCH(QString, popped);
    QFETCH(int, skipped);

    FFmpegDecodeQueue queue;
    queue.noteDecoderOpened();
    push(queue, packets.constData());
    QCOMPARE(popAll(queue, count), popped);
    QCOMPARE(queue.skipped(), static_cast<std::uint64_t>(skipped));
}

void FFmpegDecodeQueueTest::_testGoesOnWithoutKeyframe()
{
    // A decoder that has opened, and falls behind at 1200 ms: 2 s later any packet will do. Not marked as after a gap,
    // for which the decoder would drop the pictures it refers to.
    const QByteArray deltas(33, 'p');
    FFmpegDecodeQueue queue;
    push(queue, "K");
    QCOMPARE(popAll(queue, 1), QStringLiteral("|0"));
    queue.noteDecoderOpened();
    push(queue, deltas.constData(), 100);
    QCOMPARE(popAll(queue, 2), QStringLiteral("3200 3300"));
    QCOMPARE(queue.skipped(), 31U);

    // The next wait has its own 2 s, which a keyframe ends as before.
    queue.skipToKeyframe();
    push(queue, "pppK", 3400);
    QCOMPARE(popAll(queue, 1), QStringLiteral("|3700"));

    // Packets nobody was to see don't end the wait for a keyframe.
    queue.drop();
    push(queue, deltas.constData(), 3800);
    push(queue, "K", 7100);
    QCOMPARE(popAll(queue, 1), QStringLiteral("|7100"));
}

void FFmpegDecodeQueueTest::_testKeepsPacketsWhileDecoderOpens()
{
    // Opening takes the decoder 3300 ms, from its first packet on. It gets those that came meanwhile.
    FFmpegDecodeQueue queue;
    push(queue, "K");
    QCOMPARE(popAll(queue, 1), QStringLiteral("|0"));
    push(queue, QByteArray(33, 'p').constData(), 100);
    queue.noteDecoderOpened();
    push(queue, "p", 3400);
    QCOMPARE(popAll(queue, 2), QStringLiteral("100 200"));
    QCOMPARE(queue.skipped(), 0U);

    // It has 1 s to catch up: 300 to 3400 are dropped, and the one that arrives.
    push(queue, "p", 4400);
    QCOMPARE(queue.skipped(), 33U);
}

void FFmpegDecodeQueueTest::_testDropWaitsForKeyframe()
{
    FFmpegDecodeQueue queue;
    push(queue, "Kpp");
    queue.drop();
    push(queue, "ppKp", 300);
    QCOMPARE(popAll(queue, 2), QStringLiteral("|500 600"));
    // Nobody was to see them.
    QCOMPARE(queue.skipped(), 0U);
}

void FFmpegDecodeQueueTest::_testSkipToKeyframe()
{
    FFmpegDecodeQueue queue;
    push(queue, "KppKp");
    QCOMPARE(popAll(queue, 2), QStringLiteral("|0 100"));
    queue.skipToKeyframe();
    QCOMPARE(popAll(queue, 2), QStringLiteral("|300 400"));

    // None is queued: the next to arrive.
    push(queue, "pp", 500);
    queue.skipToKeyframe();
    push(queue, "pK", 700);
    QCOMPARE(popAll(queue, 1), QStringLiteral("|800"));
    // With the packet popped last, each time.
    QCOMPARE(queue.skipped(), 6U);
}

void FFmpegDecodeQueueTest::_testCloseEndsPop()
{
    FFmpegDecodeQueue queue;
    std::future<bool> ended = std::async(std::launch::async, [&queue] { return !queue.pop(); });
    queue.close();
    QCOMPARE(ended.wait_for(TestTimeout::mediumDuration()), std::future_status::ready);
    QVERIFY(ended.get());

    push(queue, "K");
    QVERIFY(!queue.pop());
}

UT_REGISTER_TEST(FFmpegDecodeQueueTest, TestLabel::Unit)
