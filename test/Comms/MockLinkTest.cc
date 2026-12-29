#include "MockLinkTest.h"

#include <algorithm>

#include <QtCore/QFile>
#include <QtCore/QTextStream>
#include <QtCore/QVersionNumber>

#include "MAVLinkLib.h"
#include "MockLink.h"
#include "MockLinkRTK.h"
#include "QGCMAVLink.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTCMMAVLinkPacket.h"

namespace {

/// The value of a "# <key>: <value>" line in a parameter file header
QString paramFileHeader(const QString& fileName, const QString& key)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    const QString prefix = QStringLiteral("# %1: ").arg(key);
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine();
        if (!line.startsWith(QLatin1Char('#'))) {
            break;
        }
        if (line.startsWith(prefix)) {
            return line.mid(prefix.length());
        }
    }
    return QString();
}

/// Sends an RTCM frame as QGC does, without the packet @a lost.
void sendCorrections(MockLinkRTK& rtk, const QByteArray& frame, uint8_t& sequence, qint64 nowMs, int lost = -1)
{
    const auto packed = RTCMMAVLinkPacket::pack(frame, sequence);
    sequence = packed.nextSequenceId;
    for (qsizetype index = 0; index < packed.packets.size(); ++index) {
        if (index == lost) {
            continue;
        }
        const auto& packet = packed.packets[index];
        mavlink_gps_rtcm_data_t payload{.flags = packet.flags, .len = static_cast<uint8_t>(packet.data.size()), .data = {}};
        std::ranges::copy(packet.data, payload.data);
        mavlink_message_t message{};
        mavlink_msg_gps_rtcm_data_encode(255, MAV_COMP_ID_MISSIONPLANNER, &message, &payload);
        rtk.handleMessage(message, nowMs);
    }
}

}  // namespace

void MockLinkTest::_apmParamFileIsNewestSetNotNewerThanFirmware_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<QVersionNumber>("firmwareVersion");
    QTest::addColumn<QVersionNumber>("expectedSetVersion");

    QTest::newRow("copter default version") << int(MAV_TYPE_QUADROTOR) << QVersionNumber() << QVersionNumber(4, 7);
    QTest::newRow("copter unknown version") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(0, 0, 0) << QVersionNumber(4, 7);
    QTest::newRow("copter below oldest set") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(4, 4, 4) << QVersionNumber(4, 5);
    QTest::newRow("copter oldest set") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(4, 5, 0) << QVersionNumber(4, 5);
    QTest::newRow("copter earlier patch than set") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(4, 6, 0) << QVersionNumber(4, 6);
    QTest::newRow("copter newest set") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(4, 7, 0) << QVersionNumber(4, 7);
    QTest::newRow("copter newer than newest set") << int(MAV_TYPE_QUADROTOR) << QVersionNumber(4, 8, 0) << QVersionNumber(4, 7);
    QTest::newRow("plane oldest set") << int(MAV_TYPE_FIXED_WING) << QVersionNumber(4, 5, 0) << QVersionNumber(4, 5);
    QTest::newRow("plane newest set") << int(MAV_TYPE_FIXED_WING) << QVersionNumber(4, 7, 0) << QVersionNumber(4, 7);
    QTest::newRow("rover oldest set") << int(MAV_TYPE_GROUND_ROVER) << QVersionNumber(4, 5, 0) << QVersionNumber(4, 5);
    QTest::newRow("rover newest set") << int(MAV_TYPE_GROUND_ROVER) << QVersionNumber(4, 7, 0) << QVersionNumber(4, 7);
    QTest::newRow("sub oldest set") << int(MAV_TYPE_SUBMARINE) << QVersionNumber(4, 5, 0) << QVersionNumber(4, 5);
    QTest::newRow("sub between sets") << int(MAV_TYPE_SUBMARINE) << QVersionNumber(4, 6, 0) << QVersionNumber(4, 5);
    QTest::newRow("sub newest set") << int(MAV_TYPE_SUBMARINE) << QVersionNumber(4, 7, 0) << QVersionNumber(4, 7);
}

void MockLinkTest::_apmParamFileIsNewestSetNotNewerThanFirmware()
{
    QFETCH(int, vehicleType);
    QFETCH(QVersionNumber, firmwareVersion);
    QFETCH(QVersionNumber, expectedSetVersion);

    const MAV_TYPE mavType = static_cast<MAV_TYPE>(vehicleType);
    const QString fileName = MockLink::apmParamFile(mavType, firmwareVersion);

    const QVersionNumber setVersion = QVersionNumber::fromString(paramFileHeader(fileName, QStringLiteral("Version")));
    QCOMPARE(QVersionNumber(setVersion.majorVersion(), setVersion.minorVersion()), expectedSetVersion);
    QCOMPARE(paramFileHeader(fileName, QStringLiteral("Vehicle")), QString::fromLatin1(QGCMAVLink::vehicleClassToCanonicalString(QGCMAVLink::vehicleClass(mavType))));
}

void MockLinkTest::_apmParamSetVersionsLoadTheirOwnSet_data()
{
    QTest::addColumn<int>("vehicleType");

    QTest::newRow("copter") << int(MAV_TYPE_QUADROTOR);
    QTest::newRow("plane") << int(MAV_TYPE_FIXED_WING);
    QTest::newRow("rover") << int(MAV_TYPE_GROUND_ROVER);
    QTest::newRow("sub") << int(MAV_TYPE_SUBMARINE);
}

void MockLinkTest::_apmParamSetVersionsLoadTheirOwnSet()
{
    QFETCH(int, vehicleType);

    const MAV_TYPE mavType = static_cast<MAV_TYPE>(vehicleType);
    const QStringList versions = MockLink::apmParamSetVersions(mavType);
    QVERIFY(!versions.isEmpty());
    QCOMPARE(MockLink::apmParamFile(mavType, QVersionNumber::fromString(versions.first())), MockLink::apmParamFile(mavType, QVersionNumber()));

    QVersionNumber newer;
    for (const QString& version : versions) {
        const QVersionNumber versionNumber = QVersionNumber::fromString(version);
        if (!newer.isNull()) {
            QVERIFY2(versionNumber < newer, qPrintable(version));
        }
        newer = versionNumber;
        QCOMPARE(paramFileHeader(MockLink::apmParamFile(mavType, versionNumber), QStringLiteral("Version")), version);
    }
}

void MockLinkTest::_rtkFixFollowsCorrections()
{
    MockLinkRTK rtk;
    qint64 now = 1000;
    uint8_t sequence = 0;
    const auto sendEpoch = [&] {
        now += 1000;
        sendCorrections(rtk, GPSTest::rtcmStation1005(), sequence, now);
        sendCorrections(rtk, GPSTest::rtcmMsmFrame(1077, 12, static_cast<uint32_t>(now)), sequence, now);
        return rtk.fixType(now);
    };
    QCOMPARE(rtk.fixType(now), GPS_FIX_TYPE_3D_FIX);
    QCOMPARE(sendEpoch(), GPS_FIX_TYPE_3D_FIX);
    QCOMPARE(sendEpoch(), GPS_FIX_TYPE_RTK_FLOAT);
    QCOMPARE(sendEpoch(), GPS_FIX_TYPE_RTK_FLOAT);
    QCOMPARE(sendEpoch(), GPS_FIX_TYPE_RTK_FIXED);

    const qint64 timeout = MockLinkRTK::CORRECTION_TIMEOUT.count();
    QCOMPARE(rtk.fixType(now + timeout - 1), GPS_FIX_TYPE_RTK_FIXED);
    now += timeout;
    QCOMPARE(rtk.fixType(now), GPS_FIX_TYPE_3D_FIX);
    // Corrections that return start over.
    (void) sendEpoch();
    QCOMPARE(sendEpoch(), GPS_FIX_TYPE_RTK_FLOAT);
}

void MockLinkTest::_rtkFixNeedsUsableCorrections_data()
{
    QTest::addColumn<bool>("stationPosition");
    QTest::addColumn<bool>("observations");
    QTest::addColumn<int>("lostFragment");
    QTest::newRow("no-station-position") << false << true << -1;
    QTest::newRow("no-observations") << true << false << -1;
    QTest::newRow("first-fragment-lost") << true << true << 0;
    QTest::newRow("last-fragment-lost") << true << true << 1;
}

void MockLinkTest::_rtkFixNeedsUsableCorrections()
{
    QFETCH(bool, stationPosition);
    QFETCH(bool, observations);
    QFETCH(int, lostFragment);
    MockLinkRTK rtk;
    uint8_t sequence = 0;
    for (qint64 now = 1000; now <= 5000; now += 1000) {
        if (stationPosition) {
            sendCorrections(rtk, GPSTest::rtcmStation1005(), sequence, now);
        }
        if (observations) {
            sendCorrections(rtk, GPSTest::rtcmMsmFrame(1077, 12, static_cast<uint32_t>(now)), sequence, now, lostFragment);
        }
        QCOMPARE(rtk.fixType(now), GPS_FIX_TYPE_3D_FIX);
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(MockLinkTest)
