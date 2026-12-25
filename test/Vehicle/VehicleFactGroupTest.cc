#include "VehicleFactGroupTest.h"

#include <QtGui/QVector3D>

#include "MAVLinkLib.h"
#include "MockLink.h"
#include "Vehicle.h"
#include "VehicleFactGroup.h"

UT_REGISTER_TEST(VehicleFactGroupTest)

namespace {

/// MAVLink 2, so the extension fields are sent: a MAVLink 1 frame ends before them
mavlink_message_t navControllerOutputMessage(const mavlink_nav_controller_output_t& navControllerOutput)
{
    mavlink_status_t status{};
    mavlink_message_t message{};
    (void) mavlink_msg_nav_controller_output_encode_status(1, MAV_COMP_ID_AUTOPILOT1, &status, &message, &navControllerOutput);
    return message;
}

/// VFR_HUD at 100 m then 95 m AMSL, so altitudeTuning, which is relative to the first, reads -5 m. Air speed 20 m/s.
void sendVfrHud(VehicleFactGroup& factGroup)
{
    for (const float alt : {100.0f, 95.0f}) {
        mavlink_vfr_hud_t vfrHud{};
        vfrHud.alt = alt;
        vfrHud.airspeed = 20.0f;
        mavlink_status_t status{};
        mavlink_message_t message{};
        (void) mavlink_msg_vfr_hud_encode_status(1, MAV_COMP_ID_AUTOPILOT1, &status, &message, &vfrHud);
        factGroup.handleMessage(nullptr, message);
    }
}

/// NaN expects the setpoint hidden
bool setpointIs(const Fact* fact, double expected)
{
    const QVariant value = fact->rawValue();
    if (!value.isValid()) {
        return false;
    }
    if (qIsNaN(expected)) {
        return qIsNaN(value.toDouble());
    }
    return qAbs(value.toDouble() - expected) < 1e-3;
}

}  // namespace

void VehicleFactGroupTest::_attitudeQuaternionReprOffsetRates_data()
{
    QTest::addColumn<QVector3D>("bodyRates");
    QTest::addColumn<QVector3D>("displayRates");

    // PX4 tailsitter in fixed-wing mode: repr_offset_q is +90 deg about pitch, so display X is body -Z
    QTest::newRow("yaw") << QVector3D(0.0f, 0.0f, 0.5f) << QVector3D(-0.5f, 0.0f, 0.0f);
    QTest::newRow("roll") << QVector3D(0.5f, 0.0f, 0.0f) << QVector3D(0.0f, 0.0f, 0.5f);
    QTest::newRow("pitch") << QVector3D(0.0f, 0.3f, 0.0f) << QVector3D(0.0f, 0.3f, 0.0f);
}

void VehicleFactGroupTest::_attitudeQuaternionReprOffsetRates()
{
    QFETCH(QVector3D, bodyRates);
    QFETCH(QVector3D, displayRates);

    _connectMockLink(MAV_AUTOPILOT_PX4);
    QVERIFY(vehicle());

    const float reprOffset[4] = {static_cast<float>(M_SQRT1_2), 0.0f, static_cast<float>(M_SQRT1_2), 0.0f};
    mavlink_message_t message{};
    (void) mavlink_msg_attitude_quaternion_pack(vehicle()->id(), vehicle()->compId(), &message, 0, 1.0f, 0.0f, 0.0f, 0.0f, bodyRates.x(), bodyRates.y(), bodyRates.z(), reprOffset);

    VehicleFactGroup factGroup;
    factGroup.handleMessage(vehicle(), message);

    QVERIFY(qAbs(factGroup.rollRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.x())) < 1e-3);
    QVERIFY(qAbs(factGroup.pitchRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.y())) < 1e-3);
    QVERIFY(qAbs(factGroup.yawRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.z())) < 1e-3);
}

void VehicleFactGroupTest::_altitudeTuningSetpoint_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<int>("componentId");
    QTest::addColumn<int>("majorVersion");
    QTest::addColumn<int>("minorVersion");
    QTest::addColumn<int>("patchVersion");
    QTest::addColumn<float>("altError");
    QTest::addColumn<double>("expectedSetpoint");

    constexpr MAV_AUTOPILOT px4 = MAV_AUTOPILOT_PX4;
    constexpr MAV_AUTOPILOT ardupilot = MAV_AUTOPILOT_ARDUPILOTMEGA;
    constexpr int autopilotComp = MAV_COMP_ID_AUTOPILOT1;
    constexpr int companionComp = MAV_COMP_ID_ONBOARD_COMPUTER;

    // altitudeTuning reads -5 m. PX4 sends alt_error as setpoint minus current altitude.
    QTest::newRow("px4-1.14-below-setpoint") << px4 << autopilotComp << 1 << 14 << 0 << 3.0f << -2.0;
    QTest::newRow("px4-1.14-above-setpoint") << px4 << autopilotComp << 1 << 14 << 0 << -3.0f << -8.0;
    // Until AUTOPILOT_VERSION arrives, the current convention is assumed. The copy keeps operator<< from
    // binding a reference to versionNotSetValue, which has no out-of-line definition.
    const int notSet = Vehicle::versionNotSetValue;
    QTest::newRow("arducopter-version-not-set") << ardupilot << autopilotComp << notSet << notSet << notSet << 3.0f << -2.0;
    // ArduCopter sends setpoint minus current altitude, as Plane, QuadPlane and Sub do
    QTest::newRow("arducopter-4.6-below-setpoint") << ardupilot << autopilotComp << 4 << 6 << 0 << 3.0f << -2.0;
    QTest::newRow("arducopter-4.6-above-setpoint") << ardupilot << autopilotComp << 4 << 6 << 0 << -3.0f << -8.0;
    // except 4.7.0 through 4.7.3, which send current altitude minus setpoint
    QTest::newRow("arducopter-4.7.0-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 0 << -3.0f << -2.0;
    QTest::newRow("arducopter-4.7.3-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 3 << -3.0f << -2.0;
    QTest::newRow("arducopter-4.7.3-above-setpoint") << ardupilot << autopilotComp << 4 << 7 << 3 << 3.0f << -8.0;
    QTest::newRow("arducopter-4.7.4-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 4 << 3.0f << -2.0;
    // Only the autopilot runs the firmware whose version is checked, so other components are left alone
    QTest::newRow("arducopter-4.7.3-companion") << ardupilot << companionComp << 4 << 7 << 3 << 3.0f << -2.0;
}

void VehicleFactGroupTest::_altitudeTuningSetpoint()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(int, componentId);
    QFETCH(int, majorVersion);
    QFETCH(int, minorVersion);
    QFETCH(int, patchVersion);
    QFETCH(float, altError);
    QFETCH(double, expectedSetpoint);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    _connectMockLink(autopilot);
    QVERIFY(vehicle());
    QCOMPARE(vehicle()->px4Firmware(), autopilot == MAV_AUTOPILOT_PX4);
    QCOMPARE(vehicle()->apmFirmware(), autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA);
    vehicle()->setFirmwareVersion(majorVersion, minorVersion, patchVersion);

    // Sent through MockLink, so the messages take the same path into Vehicle as real telemetry
    const quint32 systemId = mockLink()->vehicleId();
    mavlink_message_t message{};

    // the first VFR_HUD sets the offset that altitudeTuning is relative to
    for (const float alt : {100.0f, 95.0f}) {
        mavlink_vfr_hud_t vfrHud{};
        vfrHud.alt = alt;
        (void) mavlink_msg_vfr_hud_encode(systemId, MAV_COMP_ID_AUTOPILOT1, &message, &vfrHud);
        mockLink()->respondWithMavlinkMessage(message);
    }
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->altitudeTuning()->rawValue().toDouble(), -5.0, TestTimeout::mediumMs());

    mavlink_nav_controller_output_t navControllerOutput{};
    navControllerOutput.alt_error = altError;
    (void) mavlink_msg_nav_controller_output_encode(systemId, static_cast<uint8_t>(componentId), &message, &navControllerOutput);
    mockLink()->respondWithMavlinkMessage(message);
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->altitudeTuningSetpoint()->rawValue().toDouble(), expectedSetpoint, TestTimeout::mediumMs());
}

void VehicleFactGroupTest::_navControllerOutputLegacySender()
{
    VehicleFactGroup factGroup;
    sendVfrHud(factGroup);
    QCOMPARE(factGroup.altitudeTuning()->rawValue().toDouble(), -5.0);

    // No setpoint_flags: a sender which predates the setpoint fields, handled as before
    mavlink_nav_controller_output_t navControllerOutput{};
    navControllerOutput.nav_bearing = 45;
    navControllerOutput.alt_error = 3.0f;
    navControllerOutput.aspd_error = 2.0f;
    navControllerOutput.wp_dist = 50;
    factGroup.handleMessage(nullptr, navControllerOutputMessage(navControllerOutput));

    QCOMPARE(factGroup.altitudeTuningSetpoint()->rawValue().toDouble(), -2.0);
    QCOMPARE(factGroup.airSpeedSetpoint()->rawValue().toDouble(), 18.0);
    QCOMPARE(factGroup.distanceToNextWP()->rawValue().toDouble(), 50.0);
    // nav_bearing is heading for some senders and course for others
    QVERIFY(setpointIs(factGroup.headingSetpoint(), qQNaN()));
    QVERIFY(setpointIs(factGroup.courseSetpoint(), qQNaN()));
    QVERIFY(setpointIs(factGroup.groundSpeedSetpoint(), qQNaN()));
    // aspd_error's units depend on the sender
    QVERIFY(setpointIs(factGroup.speedError(), qQNaN()));
}

void VehicleFactGroupTest::_navControllerOutputSetpoints_data()
{
    QTest::addColumn<int>("flags");
    QTest::addColumn<int>("speedType");
    QTest::addColumn<float>("altError");
    QTest::addColumn<float>("aspdError");
    QTest::addColumn<float>("speedError");
    QTest::addColumn<int>("navHeading");
    QTest::addColumn<float>("navAlt");
    QTest::addColumn<float>("navSpeed");
    QTest::addColumn<int>("navCourse");
    QTest::addColumn<double>("altitudeTuningSetpoint");
    QTest::addColumn<double>("airSpeedSetpoint");
    QTest::addColumn<double>("groundSpeedSetpoint");
    QTest::addColumn<double>("headingSetpoint");
    QTest::addColumn<double>("courseSetpoint");
    QTest::addColumn<double>("speedErrorSetpoint");

    constexpr int course = NAV_CONTROLLER_SETPOINT_FLAGS_NAV_COURSE_VALID;
    constexpr int heading = NAV_CONTROLLER_SETPOINT_FLAGS_NAV_HEADING_VALID;
    constexpr int altitude = NAV_CONTROLLER_SETPOINT_FLAGS_NAV_ALT_VALID;
    constexpr int speed = NAV_CONTROLLER_SETPOINT_FLAGS_NAV_SPEED_VALID;
    constexpr int aboveTerrain = NAV_CONTROLLER_SETPOINT_FLAGS_ALTITUDE_ABOVE_TERRAIN;
    constexpr int eas = NAV_CONTROLLER_SPEED_TYPE_EQUIVALENT_AIRSPEED;
    constexpr int tas = NAV_CONTROLLER_SPEED_TYPE_TRUE_AIRSPEED;
    constexpr int groundspeed = NAV_CONTROLLER_SPEED_TYPE_GROUNDSPEED;
    constexpr int water = NAV_CONTROLLER_SPEED_TYPE_SPEED_THROUGH_WATER;
    const double hidden = qQNaN();

    // altitudeTuning reads -5 m, VFR_HUD.alt 95 m less the first VFR_HUD.alt, 100 m. Air speed is 20 m/s.
    // Columns: flags, speed_type, alt_error, aspd_error, speed_error, nav_heading, nav_alt, nav_speed, nav_course
    // (nav_heading and nav_course in centidegrees), then the expected altitudeTuningSetpoint, airSpeedSetpoint,
    // groundSpeedSetpoint, headingSetpoint, courseSetpoint and speedError.
    QTest::newRow("copter-groundspeed") << (course | heading | altitude | speed) << groundspeed << 3.0f << 0.0f << 1.0f << 9000 << 98.0f << 5.0f << 8000 << -2.0 << hidden << 5.0
                                        << 90.0 << 80.0 << 1.0;
    // ArduPlane sends aspd_error in cm/s, which is legacy and not used
    QTest::newRow("plane-eas") << (course | altitude | speed) << eas << 15.0f << 300.0f << 0.0f << 0 << 110.0f << 22.0f << 27000 << 10.0 << 22.0 << hidden << hidden << 270.0
                               << 0.0;
    // nav_speed gives the airspeed setpoint, not air speed + speed_error (25 m/s, the vehicle having moved on)
    QTest::newRow("plane-eas-speed-error") << speed << eas << 0.0f << 300.0f << 5.0f << 0 << 0.0f << 22.0f << 0 << hidden << 22.0 << hidden << hidden << hidden << 5.0;
    QTest::newRow("tas") << speed << tas << 0.0f << 0.0f << 1.5f << 0 << 0.0f << 30.0f << 0 << hidden << 30.0 << hidden << hidden << hidden << 1.5;
    // Reversing 0.5 m/s slower than wanted: speed_error is signed like nav_speed
    QTest::newRow("reversing") << speed << groundspeed << 0.0f << 0.0f << -0.5f << 0 << 0.0f << -1.5f << 0 << hidden << hidden << -1.5 << hidden << hidden << -0.5;
    // A speed through water has no setpoint fact, but its speed error is shown
    QTest::newRow("speed-through-water") << speed << water << 0.0f << 0.0f << 0.25f << 0 << 0.0f << 2.0f << 0 << hidden << hidden << hidden << hidden << hidden << 0.25;
    // NAV_SPEED_VALID covers speed_error too: without it there is no speed setpoint, from either error field, and no
    // speed error
    QTest::newRow("speed-error-without-speed") << heading << eas << 0.0f << 2.0f << 2.0f << 9000 << 0.0f << 0.0f << 0 << hidden << hidden << hidden << 90.0 << hidden << hidden;
    // A sender which does not know its current speed sends a NaN speed_error, with a valid setpoint
    QTest::newRow("speed-error-unknown") << speed << eas << 0.0f << 0.0f << static_cast<float>(hidden) << 0 << 0.0f << 22.0f << 0 << hidden << 22.0 << hidden << hidden << hidden
                                         << hidden;
    // nav_alt, not alt_error, gives the altitude setpoint
    QTest::newRow("altitude-from-nav-alt") << altitude << eas << 3.0f << 0.0f << 0.0f << 0 << 120.0f << 0.0f << 0 << 20.0 << hidden << hidden << hidden << hidden << hidden;
    // An altitude above terrain is not an AMSL altitude
    QTest::newRow("altitude-above-terrain") << (altitude | aboveTerrain) << eas << 2.0f << 0.0f << 0.0f << 0 << 30.0f << 0.0f << 0 << hidden << hidden << hidden << hidden << hidden
                                            << hidden;
    // Without their flags, alt_error and aspd_error are not used
    QTest::newRow("heading-only") << heading << eas << 3.0f << 2.0f << 0.0f << 35999 << 0.0f << 0.0f << 0 << hidden << hidden << hidden << 359.99 << hidden << hidden;
    QTest::newRow("angles-at-limits") << (heading | course) << eas << 0.0f << 0.0f << 0.0f << 0 << 0.0f << 0.0f << 35999 << hidden << hidden << hidden << 0.0 << 359.99 << hidden;
    // Not valid angles: hidden, not wrapped into plausible ones
    QTest::newRow("angles-out-of-range") << (heading | course) << eas << 0.0f << 0.0f << 0.0f << 36000 << 0.0f << 0.0f << 65535 << hidden << hidden << hidden << hidden << hidden
                                         << hidden;
}

void VehicleFactGroupTest::_navControllerOutputSetpoints()
{
    QFETCH(int, flags);
    QFETCH(int, speedType);
    QFETCH(float, altError);
    QFETCH(float, aspdError);
    QFETCH(float, speedError);
    QFETCH(int, navHeading);
    QFETCH(float, navAlt);
    QFETCH(float, navSpeed);
    QFETCH(int, navCourse);
    QFETCH(double, altitudeTuningSetpoint);
    QFETCH(double, airSpeedSetpoint);
    QFETCH(double, groundSpeedSetpoint);
    QFETCH(double, headingSetpoint);
    QFETCH(double, courseSetpoint);
    QFETCH(double, speedErrorSetpoint);

    VehicleFactGroup factGroup;
    sendVfrHud(factGroup);
    QCOMPARE(factGroup.altitudeTuning()->rawValue().toDouble(), -5.0);

    mavlink_nav_controller_output_t navControllerOutput{};
    navControllerOutput.nav_bearing = 45;
    navControllerOutput.alt_error = altError;
    navControllerOutput.aspd_error = aspdError;
    navControllerOutput.setpoint_flags = static_cast<uint8_t>(flags);
    navControllerOutput.speed_type = static_cast<uint8_t>(speedType);
    navControllerOutput.nav_heading = static_cast<uint16_t>(navHeading);
    navControllerOutput.nav_alt = navAlt;
    navControllerOutput.nav_speed = navSpeed;
    navControllerOutput.nav_course = static_cast<uint16_t>(navCourse);
    navControllerOutput.speed_error = speedError;
    factGroup.handleMessage(nullptr, navControllerOutputMessage(navControllerOutput));

    QVERIFY(setpointIs(factGroup.altitudeTuningSetpoint(), altitudeTuningSetpoint));
    QVERIFY(setpointIs(factGroup.airSpeedSetpoint(), airSpeedSetpoint));
    QVERIFY(setpointIs(factGroup.groundSpeedSetpoint(), groundSpeedSetpoint));
    QVERIFY(setpointIs(factGroup.headingSetpoint(), headingSetpoint));
    QVERIFY(setpointIs(factGroup.courseSetpoint(), courseSetpoint));
    QVERIFY(setpointIs(factGroup.speedError(), speedErrorSetpoint));
}

void VehicleFactGroupTest::_navControllerOutputFlagsThenNone()
{
    VehicleFactGroup factGroup;
    sendVfrHud(factGroup);

    mavlink_nav_controller_output_t navControllerOutput{};
    navControllerOutput.alt_error = 3.0f;
    navControllerOutput.aspd_error = 2.0f;
    navControllerOutput.setpoint_flags = NAV_CONTROLLER_SETPOINT_FLAGS_NAV_COURSE_VALID | NAV_CONTROLLER_SETPOINT_FLAGS_NAV_HEADING_VALID |
        NAV_CONTROLLER_SETPOINT_FLAGS_NAV_ALT_VALID | NAV_CONTROLLER_SETPOINT_FLAGS_NAV_SPEED_VALID;
    navControllerOutput.speed_type = NAV_CONTROLLER_SPEED_TYPE_EQUIVALENT_AIRSPEED;
    navControllerOutput.nav_heading = 9000;
    navControllerOutput.nav_alt = 98.0f;
    navControllerOutput.nav_speed = 22.0f;
    navControllerOutput.nav_course = 8000;
    navControllerOutput.speed_error = 2.0f;
    factGroup.handleMessage(nullptr, navControllerOutputMessage(navControllerOutput));

    QVERIFY(setpointIs(factGroup.altitudeTuningSetpoint(), -2.0));
    QVERIFY(setpointIs(factGroup.airSpeedSetpoint(), 22.0));
    QVERIFY(setpointIs(factGroup.headingSetpoint(), 90.0));
    QVERIFY(setpointIs(factGroup.courseSetpoint(), 80.0));
    QVERIFY(setpointIs(factGroup.speedError(), 2.0));

    // Having sent flags, the sender controls nothing (disarmed, landed, a manual mode): the setpoints are hidden, not
    // taken from the legacy fields as for a sender which predates the setpoint fields
    navControllerOutput = mavlink_nav_controller_output_t{};
    navControllerOutput.alt_error = 3.0f;
    navControllerOutput.aspd_error = 2.0f;
    navControllerOutput.nav_bearing = 45;
    factGroup.handleMessage(nullptr, navControllerOutputMessage(navControllerOutput));

    const double hidden = qQNaN();
    QVERIFY(setpointIs(factGroup.altitudeTuningSetpoint(), hidden));
    QVERIFY(setpointIs(factGroup.airSpeedSetpoint(), hidden));
    QVERIFY(setpointIs(factGroup.groundSpeedSetpoint(), hidden));
    QVERIFY(setpointIs(factGroup.headingSetpoint(), hidden));
    QVERIFY(setpointIs(factGroup.courseSetpoint(), hidden));
    QVERIFY(setpointIs(factGroup.speedError(), hidden));
}
