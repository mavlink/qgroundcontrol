#include "MockLinkTest.h"

#include <QtCore/QFile>
#include <QtCore/QTextStream>
#include <QtCore/QVersionNumber>

#include "MAVLinkLib.h"
#include "MockLink.h"
#include "QGCMAVLink.h"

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

UT_REGISTER_TEST_LIGHTWEIGHT(MockLinkTest, TestLabel::Unit, TestLabel::Comms)
