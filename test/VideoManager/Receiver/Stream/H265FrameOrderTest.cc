#include "H265FrameOrderTest.h"

#include <random>

#include "DamagedStream.h"
#include "H265FrameOrder.h"

namespace {

// x265's, of a stream without B-frames and of one with them: a VPS, an SPS and a PPS.
const QByteArray kInOrder = QByteArrayLiteral(
    "0101600000009000000000003cf000fcfdf8f800000f03a00001001840010c01ffff01600000030090000003000003003c928090a10001002942010101600000030090000003000003003ca00a080f16592a4932bc05a0"
    "20000003002000000303c1a2000100074401c172b46240");
const QByteArray kReordering = QByteArrayLiteral(
    "0101600000009000000000003cf000fcfdf8f800000f03a00001001840010c01ffff01600000030090000003000003003c959409a10001002a42010101600000030090000003000003003ca00a080f16595964932bc05a"
    "020000030002000003003c10a2000100074401c172b46240");

}  // namespace

void H265FrameOrderTest::_testReadsRecord_data()
{
    QTest::addColumn<QByteArray>("record");
    QTest::addColumn<bool>("inOrder");

    // The SPS of the first, for two more temporal sub-layers: one with a profile and a level, and one without.
    const QByteArray subLayers = QByteArrayLiteral(
        "0101600000009000000000003cf000fcfdf8f800000f01a10001003d42010501600000030090000003000003003cc00001600000030090000003000003003ca00a080f165928944a924caf01680800000300080000"
        "0300f040");
    QTest::newRow("in order") << kInOrder << true;
    QTest::newRow("reordering") << kReordering << false;
    QTest::newRow("sub-layers, in order") << subLayers << true;
    QTest::newRow("no parameter sets") << kInOrder.first(44) + QByteArrayLiteral("00") << false;
    QTest::newRow("cut short") << kInOrder.first(150) << false;
    QTest::newRow("empty") << QByteArray() << false;
}

void H265FrameOrderTest::_testReadsRecord()
{
    QFETCH(QByteArray, record);
    QFETCH(bool, inOrder);

    QCOMPARE(h265FramesKeepOrder(QByteArray::fromHex(record)), inOrder);
}

void H265FrameOrderTest::_testDamagedRecords()
{
    const QByteArray record = QByteArray::fromHex(kReordering);
    std::mt19937 random(1);
    int inOrder = 0;
    for (int i = 0; i < 20000; ++i) {
        inOrder += h265FramesKeepOrder(damaged(record, random)) ? 1 : 0;
    }
    // Damage seldom turns the one into the other.
    QVERIFY2(inOrder < 2000, qPrintable(QString::number(inOrder)));
}

UT_REGISTER_TEST_LIGHTWEIGHT(H265FrameOrderTest)
