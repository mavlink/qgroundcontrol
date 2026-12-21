#include "FirmwarePluginTest.h"

#include <QtCore/QString>

#include "APMFirmwarePlugin.h"
#include "ArduCopterFirmwarePlugin.h"
#include "ArduSubFirmwarePlugin.h"
#include "FirmwarePlugin.h"
#include "Vehicle.h"

void FirmwarePluginTest::_stableFirmwareNotifiedOncePerVersion_data()
{
    QTest::addColumn<QString>("latest");
    QTest::addColumn<QString>("seen");
    QTest::addColumn<bool>("expected");

    QTest::newRow("never seen") << "4.6.2" << "" << true;
    QTest::newRow("already seen") << "4.6.2" << "4.6.2" << false;
    QTest::newRow("newer than seen") << "4.6.3" << "4.6.2" << true;
    QTest::newRow("older than seen") << "4.6.1" << "4.6.2" << false;
    QTest::newRow("corrupt setting") << "4.6.2" << "junk" << true;
    QTest::newRow("unparseable latest") << "junk" << "" << false;
}

void FirmwarePluginTest::_stableFirmwareNotifiedOncePerVersion()
{
    QFETCH(QString, latest);
    QFETCH(QString, seen);
    QFETCH(bool, expected);

    QCOMPARE(FirmwarePlugin::isStableFirmwareVersionUnseen(latest, seen), expected);
}

void FirmwarePluginTest::_minimumSupportedVersionWarning_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<QVersionNumber>("version");
    QTest::addColumn<QString>("expectedWarning");

    const QVersionNumber notSet;
    const QString unknown = QStringLiteral("Unable to determine the firmware version");
    const QString unsupported = QStringLiteral("running firmware version %1\\. Versions older than .* %2 are unsupported");

    QTest::newRow("px4 below") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << QVersionNumber(1, 13, 3) << unsupported.arg("1.13.3", "1.14.0");
    QTest::newRow("px4 minimum") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << QVersionNumber(1, 14, 0) << QString();
    QTest::newRow("px4 unknown") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << notSet << unknown;
    QTest::newRow("copter below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << QVersionNumber(4, 4, 4) << unsupported.arg("4.4.4", "4.5.0");
    QTest::newRow("copter minimum") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << QVersionNumber(4, 5, 0) << QString();
    QTest::newRow("copter unknown") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << notSet << unknown;
    QTest::newRow("plane below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_FIXED_WING << QVersionNumber(4, 4, 4) << unsupported.arg("4.4.4", "4.5.0");
    QTest::newRow("rover below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_GROUND_ROVER << QVersionNumber(4, 4, 0) << unsupported.arg("4.4.0", "4.5.0");
    QTest::newRow("sub below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_SUBMARINE << QVersionNumber(4, 1, 2) << unsupported.arg("4.1.2", "4.5.0");
    QTest::newRow("sub minimum") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_SUBMARINE << QVersionNumber(4, 5, 0) << QString();
    QTest::newRow("generic has no minimum") << MAV_AUTOPILOT_GENERIC << MAV_TYPE_QUADROTOR << notSet << QString();
}

void FirmwarePluginTest::_minimumSupportedVersionWarning()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(QVersionNumber, version);
    QFETCH(QString, expectedWarning);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    Vehicle vehicle(autopilot, vehicleType);
    if (version.isNull()) {
        vehicle.setFirmwareVersion(Vehicle::versionNotSetValue, Vehicle::versionNotSetValue, Vehicle::versionNotSetValue);
    } else {
        vehicle.setFirmwareVersion(version.majorVersion(), version.minorVersion(), version.microVersion());
    }

    // An app message which is not expected fails the test
    if (!expectedWarning.isEmpty()) {
        expectAppMessage(QRegularExpression(expectedWarning));
    }
    vehicle.firmwarePlugin()->checkMinimumSupportedVersion(&vehicle);
    if (!expectedWarning.isEmpty()) {
        verifyExpectedLogMessage();
    }
}

void FirmwarePluginTest::_arduSubHasNoRtlFlightMode()
{
    QVERIFY(ArduSubFirmwarePlugin().rtlFlightMode().isEmpty());
    QVERIFY(!ArduCopterFirmwarePlugin().rtlFlightMode().isEmpty());
}

void FirmwarePluginTest::_apmSplineWaypointOnlyForMultiRotor_data()
{
    QTest::addColumn<QGCMAVLink::VehicleClass_t>("vehicleClass");
    QTest::addColumn<bool>("expected");

    QTest::newRow("generic") << QGCMAVLink::VehicleClassGeneric << true;
    QTest::newRow("multirotor") << QGCMAVLink::VehicleClassMultiRotor << true;
    QTest::newRow("fixed wing") << QGCMAVLink::VehicleClassFixedWing << false;
    QTest::newRow("vtol") << QGCMAVLink::VehicleClassVTOL << false;
    QTest::newRow("rover") << QGCMAVLink::VehicleClassRoverBoat << false;
    QTest::newRow("sub") << QGCMAVLink::VehicleClassSub << false;
}

void FirmwarePluginTest::_apmSplineWaypointOnlyForMultiRotor()
{
    QFETCH(QGCMAVLink::VehicleClass_t, vehicleClass);
    QFETCH(bool, expected);

    const QList<MAV_CMD> commands = ArduCopterFirmwarePlugin().supportedMissionCommands(vehicleClass);
    QCOMPARE(commands.contains(MAV_CMD_NAV_SPLINE_WAYPOINT), expected);
}

void FirmwarePluginTest::_pressureOffsetRepresentativeValues_data()
{
    QTest::addColumn<quint32>("pressure");
    QTest::addColumn<qreal>("expectedOffset");

    QTest::newRow("sea level") << quint32{101325} << qreal{0.0};
    QTest::newRow("approximately 1000 meters") << quint32{90000} << qreal{-993.7585724004891};
    QTest::newRow("high altitude") << quint32{70000} << qreal{-3027.783111644925};
}

void FirmwarePluginTest::_pressureOffsetRepresentativeValues()
{
    QFETCH(quint32, pressure);
    QFETCH(qreal, expectedOffset);

    const qreal offset = APMFirmwarePlugin::calcAltOffsetP(101325, pressure);
    QVERIFY2(qAbs(offset - expectedOffset) < 1e-9, qPrintable(QStringLiteral("offset %1 differs from %2").arg(offset).arg(expectedOffset)));
}

void FirmwarePluginTest::_temperatureAdjustedOffsetRepresentativeValues_data()
{
    QTest::addColumn<quint32>("pressure");
    QTest::addColumn<qreal>("temperature");
    QTest::addColumn<qreal>("expectedOffset");

    QTest::newRow("sea level") << quint32{101325} << qreal{15.0} << qreal{0.0};
    QTest::newRow("moderate altitude warm") << quint32{90000} << qreal{15.0} << qreal{-994.2761179120674};
    QTest::newRow("high altitude cold") << quint32{70000} << qreal{-40.0} << qreal{-2451.1375213708234};
}

void FirmwarePluginTest::_temperatureAdjustedOffsetRepresentativeValues()
{
    QFETCH(quint32, pressure);
    QFETCH(qreal, temperature);
    QFETCH(qreal, expectedOffset);

    const qreal offset = APMFirmwarePlugin::calcAltOffsetPT(101325, 15.0, pressure, temperature);
    QVERIFY2(qAbs(offset - expectedOffset) < 1e-9, qPrintable(QStringLiteral("offset %1 differs from %2").arg(offset).arg(expectedOffset)));
}

void FirmwarePluginTest::_pressureOffsetMonotonic()
{
    const qreal sea = APMFirmwarePlugin::calcAltOffsetP(101325, 101325);
    const qreal midAltitude = APMFirmwarePlugin::calcAltOffsetP(101325, 90000);
    const qreal highAltitude = APMFirmwarePlugin::calcAltOffsetP(101325, 70000);

    QCOMPARE(sea, 0.0);
    QVERIFY(midAltitude < sea);
    QVERIFY(highAltitude < midAltitude);
}

UT_REGISTER_TEST(FirmwarePluginTest, TestLabel::Unit, TestLabel::Vehicle)
