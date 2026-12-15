#include "RTCMMAVLinkTest.h"

#include "Corrections/Support/ScriptedCorrectionLink.h"
#include "RTCMMAVLink.h"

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
    sender.submitToOutputs(bytes);
    QCOMPARE(sender.totalBytesSubmitted(), 0ULL);
    GPSTest::ScriptedCorrectionLink first{.vehicles = {{1, true}, {2, false}}};
    GPSTest::ScriptedCorrectionLink second{.vehicles = {{3, true}}};
    sender.setOutputProvider([&] { return QList<RTCMMAVLink::Output>{first.output(), second.output()}; });
    const auto submitted = sender.submitToOutputs(bytes);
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
    const auto submitted = sender.submitToOutputs(QByteArray(360, 'R'));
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
    sender.submitToOutputs({});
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
        sender.submitToOutputs(bytes);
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

UT_REGISTER_TEST_LIGHTWEIGHT(RTCMMAVLinkTest, TestLabel::Unit)
