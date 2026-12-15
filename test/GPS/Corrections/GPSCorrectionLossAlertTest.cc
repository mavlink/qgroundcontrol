#include "GPSCorrectionLossAlertTest.h"

#include <QtTest/QTest>

#include "GPSCorrectionLossAlert.h"

namespace {

using Stream = GPSCorrectionLossAlert::Stream;
using Event = GPSCorrectionLossAlert::Event;
using Vehicles = QList<GPSCorrectionLossAlert::Vehicle>;

constexpr qint64 HOLD_OFF = GPSCorrectionLossAlert::HOLD_OFF.count();
constexpr qint64 LOSS_START = 100000;

const Vehicles RTK_VEHICLE{{.id = 1, .rtkFix = true}};
const Vehicles PLAIN_VEHICLE{{.id = 1, .rtkFix = false}};

}  // namespace

void GPSCorrectionLossAlertTest::_tellsOncePerInterruption()
{
    GPSCorrectionLossAlert alert;
    const QSet<int> selected{1};
    qint64 now = LOSS_START;
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, selected, now), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, now += HOLD_OFF - 1), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, now += 1), Event::Lost);
    QCOMPARE(alert.newlyLostVehicles(), QList<int>{1});
    QCOMPARE(alert.update(Stream::Stale, selected, now += 10 * HOLD_OFF), Event::None);

    alert.record({});
    QCOMPARE(alert.update(Stream::Fresh, selected, now += 1000), Event::None);
    alert.record(PLAIN_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, selected, now += 1000), Event::Resumed);
    QVERIFY(!alert.armed());
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, selected, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, now += HOLD_OFF), Event::Lost);
    QCOMPARE(alert.update(Stream::Stale, selected, now += 1000), Event::None);
}

void GPSCorrectionLossAlertTest::_namesDependentVehicles()
{
    GPSCorrectionLossAlert alert;
    alert.record({{7, true}, {3, false}, {2, true}, {4, true}});
    QCOMPARE(alert.update(Stream::Fresh, {7, 3, 2, 4}, LOSS_START), Event::None);
    alert.record({{4, false}});
    QCOMPARE(alert.update(Stream::Stale, {7, 3, 2, 4}, LOSS_START + 1000), Event::None);
    // Vehicle 7 disconnected during the hold-off and 4 lost its RTK fix while receiving frames.
    QCOMPARE(alert.update(Stream::Stale, {3, 2, 4}, LOSS_START + 1000 + HOLD_OFF), Event::Lost);
    QCOMPARE(alert.newlyLostVehicles(), QList<int>{2});
}

void GPSCorrectionLossAlertTest::_staysSilent_data()
{
    QTest::addColumn<Vehicles>("recipients");
    QTest::addColumn<QSet<int>>("selected");
    QTest::addColumn<qint64>("interruption");

    QTest::newRow("no-vehicle") << Vehicles{} << QSet<int>{} << 10 * HOLD_OFF;
    QTest::newRow("vehicle-without-rtk-fix") << PLAIN_VEHICLE << QSet<int>{1} << 10 * HOLD_OFF;
    QTest::newRow("selected-after-the-stream") << Vehicles{} << QSet<int>{1} << 10 * HOLD_OFF;
    QTest::newRow("vehicle-gone") << RTK_VEHICLE << QSet<int>{} << 10 * HOLD_OFF;
    QTest::newRow("stream-back-within-hold-off") << RTK_VEHICLE << QSet<int>{1} << HOLD_OFF - 1;
}

void GPSCorrectionLossAlertTest::_staysSilent()
{
    QFETCH(Vehicles, recipients);
    QFETCH(QSet<int>, selected);
    QFETCH(qint64, interruption);
    GPSCorrectionLossAlert alert;
    alert.record(recipients);
    QCOMPARE(alert.update(Stream::Stale, selected, LOSS_START), Event::None);
    QCOMPARE(alert.update(Stream::Stale, selected, LOSS_START + interruption), Event::None);
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, selected, LOSS_START + 1000 + interruption), Event::None);
}

void GPSCorrectionLossAlertTest::_interruptedRecovery()
{
    GPSCorrectionLossAlert alert;
    const QSet<int> both{1, 2};
    qint64 now = LOSS_START;
    alert.record({{1, true}, {2, true}});
    QCOMPARE(alert.update(Stream::Stale, both, now), Event::None);
    QCOMPARE(alert.update(Stream::Stale, both, now += HOLD_OFF), Event::Lost);
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, both, now += 1000), Event::None);

    // A brief second gap interrupts the recovery. Both links need a frame on the new stream.
    QCOMPARE(alert.update(Stream::Stale, both, now += 5000), Event::None);
    alert.record({{2, true}});
    QCOMPARE(alert.update(Stream::Fresh, both, now += 1000), Event::None);
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, both, now += 1000), Event::Resumed);
}

void GPSCorrectionLossAlertTest::_noRecoveryAfterDisconnect()
{
    GPSCorrectionLossAlert alert;
    alert.record(RTK_VEHICLE);
    QCOMPARE(alert.update(Stream::Stale, {1}, LOSS_START), Event::None);
    QCOMPARE(alert.update(Stream::Stale, {1}, LOSS_START + HOLD_OFF), Event::Lost);
    // The old warning must not follow a disconnected vehicle ID to its replacement.
    QCOMPARE(alert.update(Stream::Stale, {}, LOSS_START + 1000 + HOLD_OFF), Event::None);
    alert.record(PLAIN_VEHICLE);
    QCOMPARE(alert.update(Stream::Fresh, {1}, LOSS_START + 2000 + HOLD_OFF), Event::None);
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSCorrectionLossAlertTest, TestLabel::Unit)
