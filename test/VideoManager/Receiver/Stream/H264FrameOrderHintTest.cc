#include "H264FrameOrderHintTest.h"

#include <random>

#include "DamagedStream.h"
#include "H264FrameOrderHint.h"

namespace {

using FrameBuffers = H264FrameOrderHint::FrameBuffers;

const QByteArray kUntoldSps = QByteArrayLiteral("6764001face4014016e4");
/// Told that no frame is reordered, with as many frame buffers as reference frames, and with one more.
const QByteArray kFullSps = QByteArrayLiteral("6764001face4014016e80784021240");
const QByteArray kSpareSps = QByteArrayLiteral("6764001face4014016e807840212c0");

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
    // With the hint for each kind of decoder. Empty: goes as it is
    QTest::addColumn<QByteArray>("fewestBuffers");
    QTest::addColumn<QByteArray>("oneSpare");

    // x264's, without what they told of the order, and as a second, separate parser adds it.
    QTest::newRow("no VUI") << kUntoldSps << kFullSps << kSpareSps;
    QTest::newRow("frame rate only") << QByteArray("6764001facb602802dd80880000003008000001e02") << QByteArray("6764001facb602802dd80880000003008000001e07840217")
                                     << QByteArray("6764001facb602802dd80880000003008000001e0784021240");
    QTest::newRow("interlaced and cropped") << QByteArray("67640028ace501e0113f780880000003008000001e0a") << QByteArray("67640028ace501e0113f780880000003008000001e0f840212c0")
                                            << QByteArray("67640028ace501e0113f780880000003008000001e0f84021340");
    QTest::newRow("scaling lists") << QByteArray("6764001fad98bfffc221102bfffffffffffffff5a014016e40") << QByteArray("6764001fad98bfffc221102bfffffffffffffff5a014016e8078402150")
                                   << QByteArray("6764001fad98bfffc221102bfffffffffffffff5a014016e8078402170");
    QTest::newRow("every part of the VUI") << QByteArray("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261001")
                                           << QByteArray("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261003c2010a80")
                                           << QByteArray("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261003c2010b80");

    QTest::newRow("told, every buffer taken") << kFullSps << QByteArray() << kSpareSps;
    QTest::newRow("told, a buffer to spare") << kSpareSps << kFullSps << QByteArray();
    QTest::newRow("told of reordered frames") << QByteArray("6764001face4014016e80784020890") << QByteArray() << QByteArray();
    QTest::newRow("cut short") << kUntoldSps.first(12) << QByteArray() << QByteArray();
    QTest::newRow("empty") << QByteArray("67") << QByteArray() << QByteArray();
}

void H264FrameOrderHintTest::_testHintsParameterSet()
{
    QFETCH(QByteArray, sps);
    QFETCH(QByteArray, fewestBuffers);
    QFETCH(QByteArray, oneSpare);

    const auto unitOf = [](const QByteArray& hinted) { return hinted.isEmpty() ? QByteArray() : accessUnit(hinted); };
    QCOMPARE(H264FrameOrderHint(FrameBuffers::Fewest).follow(accessUnit(sps)).toHex(), unitOf(fewestBuffers).toHex());
    QCOMPARE(H264FrameOrderHint(FrameBuffers::OneSpare).follow(accessUnit(sps)).toHex(), unitOf(oneSpare).toHex());
}

void H264FrameOrderHintTest::_testStopsAtReorderedFrames()
{
    H264FrameOrderHint hint(FrameBuffers::Fewest);
    const QByteArray keyframe = accessUnit(kUntoldSps);
    QVERIFY(!hint.follow(keyframe).isEmpty());
    // P slices, of a picture whose slices all are, and of one whose may differ.
    QVERIFY(hint.follow(QByteArray::fromHex("00000141 9a2400")).isEmpty());
    QVERIFY(hint.follow(QByteArray::fromHex("00000141 e02400")).isEmpty());
    QVERIFY(!hint.follow(keyframe).isEmpty());

    QVERIFY(hint.follow(QByteArray::fromHex("00000101 9e2400")).isEmpty());
    QVERIFY(hint.follow(keyframe).isEmpty());
}

void H264FrameOrderHintTest::_testDamagedUnits()
{
    // The last has scaling lists, and every part of the VUI.
    const QList<QByteArray> units{accessUnit(kUntoldSps), accessUnit(kFullSps), accessUnit(kSpareSps),
                                  accessUnit(QByteArrayLiteral("6764001facb402802ddff80320031da808080d28000003000800000301e3240007a12000f425261001"))};
    std::mt19937 random(1);
    for (int i = 0; i < 20000; ++i) {
        const QByteArray unit = damaged(units.at(static_cast<qsizetype>(random() % static_cast<size_t>(units.size()))), random);
        for (const FrameBuffers buffers : {FrameBuffers::Fewest, FrameBuffers::OneSpare}) {
            // What is written reads back as a parameter set that has the hint.
            const QByteArray hinted = H264FrameOrderHint::give(unit, buffers);
            QVERIFY2(H264FrameOrderHint::give(hinted, buffers).isEmpty(), unit.toHex().constData());
        }
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(H264FrameOrderHintTest)
