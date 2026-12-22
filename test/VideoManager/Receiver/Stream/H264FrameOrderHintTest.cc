#include "H264FrameOrderHintTest.h"

#include "H264FrameOrderHint.h"

namespace {

const QByteArray kUntoldSps = QByteArrayLiteral("6764001face4014016e4");
const QByteArray kToldSps = QByteArrayLiteral("6764001face4014016e80784021240");

/// An access unit as cameras send it: the SPS, whose start code has four bytes, a PPS and @p slice.
QByteArray accessUnit(const QByteArray& sps, const QByteArray& slice = QByteArrayLiteral("6588840000030010"))
{
    return QByteArray::fromHex(
        "0000000109f0"
        "00000001" +
        sps +
        "0000000168ee3cb0"
        "000001" +
        slice);
}

}  // namespace

void H264FrameOrderHintTest::_testHintsParameterSet_data()
{
    QTest::addColumn<QByteArray>("sps");
    QTest::addColumn<QByteArray>("hinted");  // Empty: goes as it is

    // x264's, without what they told of the order, and as a second, separate parser adds it.
    QTest::newRow("no VUI") << kUntoldSps << kToldSps;
    QTest::newRow("frame rate only") << QByteArray("6764001facb602802dd80880000003008000001e02") << QByteArray("6764001facb602802dd80880000003008000001e07840217");
    QTest::newRow("interlaced and cropped") << QByteArray("67640028ace501e0113f780880000003008000001e0a") << QByteArray("67640028ace501e0113f780880000003008000001e0f840212c0");
    QTest::newRow("scaling lists") << QByteArray("6764001fad98bfffc221102bfffffffffffffff5a014016e40") << QByteArray("6764001fad98bfffc221102bfffffffffffffff5a014016e8078402150");
    QTest::newRow("every part of the VUI") << QByteArray("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261001")
                                           << QByteArray("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261003c2010a80");

    QTest::newRow("told") << kToldSps << QByteArray();
    QTest::newRow("cut short") << kUntoldSps.first(12) << QByteArray();
    QTest::newRow("empty") << QByteArray("67") << QByteArray();
}

void H264FrameOrderHintTest::_testHintsParameterSet()
{
    QFETCH(QByteArray, sps);
    QFETCH(QByteArray, hinted);

    const QByteArray expected = hinted.isEmpty() ? QByteArray() : accessUnit(hinted);
    QCOMPARE(H264FrameOrderHint().follow(accessUnit(sps)).toHex(), expected.toHex());
}

void H264FrameOrderHintTest::_testStopsAtReorderedFrames()
{
    H264FrameOrderHint hint;
    const QByteArray keyframe = accessUnit(kUntoldSps);
    QVERIFY(!hint.follow(keyframe).isEmpty());
    // P slices, of a picture whose slices all are, and of one whose may differ.
    QVERIFY(hint.follow(QByteArray::fromHex("00000141 9a2400")).isEmpty());
    QVERIFY(hint.follow(QByteArray::fromHex("00000141 e02400")).isEmpty());
    QVERIFY(!hint.follow(keyframe).isEmpty());

    QVERIFY(hint.follow(QByteArray::fromHex("00000101 9e2400")).isEmpty());
    QVERIFY(hint.follow(keyframe).isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(H264FrameOrderHintTest, TestLabel::Unit)
