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
    qint64 now = LOSS_START;
    QCOMPARE(alert.update(Stream::Receiving, RTK_VEHICLE, now), Event::None);

    // The fix may drop before the last frame ages out.
    QCOMPARE(alert.update(Stream::Fresh, PLAIN_VEHICLE, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, PLAIN_VEHICLE, now += HOLD_OFF - 1), Event::None);
    QCOMPARE(alert.update(Stream::Stale, PLAIN_VEHICLE, now += 1), Event::Lost);
    QCOMPARE(alert.vehicles(), QList<int>{1});
    QCOMPARE(alert.update(Stream::Stale, PLAIN_VEHICLE, now += 10 * HOLD_OFF), Event::None);

    QCOMPARE(alert.update(Stream::Receiving, PLAIN_VEHICLE, now += 1000), Event::Resumed);
    QCOMPARE(alert.update(Stream::Receiving, RTK_VEHICLE, now += 1000), Event::None);

    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, now += 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, now += HOLD_OFF), Event::Lost);
    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, now += 1000), Event::None);
}

void GPSCorrectionLossAlertTest::_namesDependentVehicles()
{
    GPSCorrectionLossAlert alert;
    const Vehicles vehicles{{.id = 7, .rtkFix = true}, {.id = 3, .rtkFix = false}, {.id = 2, .rtkFix = true}};
    QCOMPARE(alert.update(Stream::Receiving, vehicles, LOSS_START), Event::None);
    QCOMPARE(alert.update(Stream::Stale, vehicles, LOSS_START + 1000), Event::None);
    // Vehicle 7 disconnected during the hold-off. Only vehicle 2 previously reported RTK.
    const Vehicles remaining{{.id = 3, .rtkFix = false}, {.id = 2, .rtkFix = false}};
    QCOMPARE(alert.update(Stream::Stale, remaining, LOSS_START + 1000 + HOLD_OFF), Event::Lost);
    QCOMPARE(alert.vehicles(), QList<int>{2});
}

void GPSCorrectionLossAlertTest::_staysSilent_data()
{
    QTest::addColumn<Vehicles>("whileFresh");
    QTest::addColumn<Vehicles>("afterwards");
    QTest::addColumn<qint64>("interruption");

    QTest::newRow("no-vehicle") << Vehicles{} << Vehicles{} << 10 * HOLD_OFF;
    QTest::newRow("vehicle-without-rtk-fix") << PLAIN_VEHICLE << PLAIN_VEHICLE << 10 * HOLD_OFF;
    QTest::newRow("rtk-fix-after-the-stream") << PLAIN_VEHICLE << RTK_VEHICLE << 10 * HOLD_OFF;
    QTest::newRow("vehicle-gone") << RTK_VEHICLE << Vehicles{} << 10 * HOLD_OFF;
    QTest::newRow("stream-back-within-hold-off") << RTK_VEHICLE << RTK_VEHICLE << HOLD_OFF - 1;
}

void GPSCorrectionLossAlertTest::_staysSilent()
{
    QFETCH(Vehicles, whileFresh);
    QFETCH(Vehicles, afterwards);
    QFETCH(qint64, interruption);
    GPSCorrectionLossAlert alert;
    QCOMPARE(alert.update(Stream::Receiving, whileFresh, LOSS_START), Event::None);
    QCOMPARE(alert.update(Stream::Stale, afterwards, LOSS_START + 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, afterwards, LOSS_START + 1000 + interruption), Event::None);
    QCOMPARE(alert.update(Stream::Receiving, afterwards, LOSS_START + 2000 + interruption), Event::None);
}

void GPSCorrectionLossAlertTest::_noRecoveryAfterDisconnect()
{
    GPSCorrectionLossAlert alert;
    QCOMPARE(alert.update(Stream::Receiving, RTK_VEHICLE, LOSS_START), Event::None);
    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, LOSS_START + 1000), Event::None);
    QCOMPARE(alert.update(Stream::Stale, RTK_VEHICLE, LOSS_START + 1000 + HOLD_OFF), Event::Lost);
    // The old warning must not follow a disconnected vehicle ID to its replacement.
    QCOMPARE(alert.update(Stream::Stale, Vehicles{}, LOSS_START + 2000 + HOLD_OFF), Event::None);
    QCOMPARE(alert.update(Stream::Receiving, PLAIN_VEHICLE, LOSS_START + 3000 + HOLD_OFF), Event::None);
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSCorrectionLossAlertTest, TestLabel::Unit)
