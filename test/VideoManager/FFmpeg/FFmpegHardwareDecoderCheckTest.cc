#include "FFmpegHardwareDecoderCheckTest.h"

#include <chrono>

#include "FFmpegHardwareDecoderCheck.h"

void FFmpegHardwareDecoderCheckTest::_testFails_data()
{
    QTest::addColumn<QByteArray>("packets");
    QTest::addColumn<int>("intervalMs");
    QTest::addColumn<int>("failedAt");

    // A packet each: 'K' a keyframe and 'p' another one that bring nothing, 'E' a keyframe and 'e' another one the decoder
    // fails on, '*' one that brings a picture. failedAt is the index of the packet it has failed with, -1 if it hasn't.
    QTest::newRow("no picture") << QByteArray("K").append(40, 'p') << 50 << 20;
    QTest::newRow("no picture, fast stream") << QByteArray("K").append(80, 'p') << 20 << 50;
    QTest::newRow("no picture, slow stream") << QByteArray("K").append(40, 'p') << 200 << 19;
    QTest::newRow("errors") << QByteArray("Eeeeeeee") << 200 << 5;
    QTest::newRow("few errors") << QByteArray("EeKpppKppp") << 200 << -1;
    QTest::newRow("only keyframes get through") << QByteArray("EEEE") << 1000 << 2;
    QTest::newRow("no keyframe") << QByteArray(60, 'e') << 50 << -1;
    QTest::newRow("pictures") << QByteArray("K*******").repeated(10) << 50 << -1;
    QTest::newRow("pictures between errors") << QByteArray("Eeeeeeeee*").repeated(6) << 100 << -1;
    QTest::newRow("stops, noticed from the next keyframe") << QByteArray("K***ppppppppppK").append(40, 'p') << 50 << 34;
}

void FFmpegHardwareDecoderCheckTest::_testFails()
{
    QFETCH(QByteArray, packets);
    QFETCH(int, intervalMs);
    QFETCH(int, failedAt);

    FFmpegHardwareDecoderCheck check;
    FFmpegHardwareDecoderCheck::TimePoint now;
    int failed = -1;
    for (qsizetype i = 0; (i < packets.size()) && (failed < 0); ++i) {
        const char packet = packets.at(i);
        check.notePacket(now, (packet == 'K') || (packet == 'E'));
        if ((packet == 'E') || (packet == 'e')) {
            check.noteError();
        } else if (packet == '*') {
            check.notePicture();
        }
        failed = check.failed(now) ? static_cast<int>(i) : -1;
        now += std::chrono::milliseconds(intervalMs);
    }
    QCOMPARE(failed, failedAt);
}

void FFmpegHardwareDecoderCheckTest::_testWorkedAfterEnoughPictures()
{
    FFmpegHardwareDecoderCheck check;
    for (int i = 1; i < FFmpegHardwareDecoderCheck::kWorkingPictures; ++i) {
        check.notePicture();
    }
    QVERIFY(!check.worked());
    check.notePicture();
    QVERIFY(check.worked());
}

UT_REGISTER_TEST_LIGHTWEIGHT(FFmpegHardwareDecoderCheckTest, TestLabel::Unit)
