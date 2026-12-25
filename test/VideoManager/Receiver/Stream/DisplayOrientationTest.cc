#include "DisplayOrientationTest.h"

#include <random>

#include "DamagedStream.h"
#include "DisplayOrientation.h"

void DisplayOrientationTest::_testDamagedUnits_data()
{
    QTest::addColumn<bool>("h265");
    QTest::addColumn<int>("lengthSize");
    QTest::addColumn<QByteArray>("unit");

    // A display orientation SEI message, a quarter turn clockwise, and the first slice of a sequence.
    QTest::newRow("h264, byte-stream") << false << 0 << QByteArray::fromHex("00000001 062f0318001080 000001 6588840000030010");
    QTest::newRow("h264, lengths") << false << 4 << QByteArray::fromHex("00000007 062f0318001080 00000008 6588840000030010");
    QTest::newRow("h265, byte-stream") << true << 0 << QByteArray::fromHex("00000001 4e012f0318001080 000001 2601af0800000300");
}

void DisplayOrientationTest::_testDamagedUnits()
{
    QFETCH(bool, h265);
    QFETCH(int, lengthSize);
    QFETCH(QByteArray, unit);

    const H26xLayout layout{.h265 = h265, .lengthSize = lengthSize};
    std::mt19937 random(1);
    DisplayOrientationTracker tracker;
    for (int i = 0; i < 20000; ++i) {
        if (const std::optional<DisplayOrientation> orientation = tracker.follow(damaged(unit, random), layout)) {
            QVERIFY((orientation->clockwiseQuarters >= 0) && (orientation->clockwiseQuarters <= 3));
        }
    }
    QCOMPARE(tracker.follow(unit, layout), std::optional(DisplayOrientation{.mirrored = false, .clockwiseQuarters = 1}));
}

UT_REGISTER_TEST_LIGHTWEIGHT(DisplayOrientationTest)
