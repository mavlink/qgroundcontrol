#include "VehicleFactGroup.h"

#include <cmath>

#include <QtGui/QQuaternion>
#include <QtGui/QVector3D>

#include "MAVLinkLib.h"
#include "QGCMath.h"
#include "Vehicle.h"

namespace {

/// NAV_CONTROLLER_OUTPUT carries compass angles in centidegrees, 0 to 35999: anything above is not a valid angle,
/// and is hidden (NaN) rather than wrapped into a plausible one
double compassDegreesOrNaN(uint16_t centidegrees)
{
    return (centidegrees <= 35999) ? (centidegrees / 100.0) : qQNaN();
}

}  // namespace

VehicleFactGroup::VehicleFactGroup(QObject* parent)
    : FactGroup(100, QStringLiteral(":/json/Vehicle/VehicleFact.json"), parent)
{
    _addFact(&_rollFact);
    _addFact(&_pitchFact);
    _addFact(&_headingFact);
    _addFact(&_headingSetpointFact);
    _addFact(&_courseSetpointFact);
    _addFact(&_rollRateFact);
    _addFact(&_pitchRateFact);
    _addFact(&_yawRateFact);
    _addFact(&_groundSpeedFact);
    _addFact(&_groundSpeedSetpointFact);
    _addFact(&_speedErrorFact);
    _addFact(&_airSpeedFact);
    _addFact(&_airSpeedSetpointFact);
    _addFact(&_climbRateFact);
    _addFact(&_altitudeRelativeFact);
    _addFact(&_altitudeAMSLFact);
    _addFact(&_altitudeAboveTerrFact);
    _addFact(&_altitudeTuningFact);
    _addFact(&_altitudeTuningSetpointFact);
    _addFact(&_xTrackErrorFact);
    _addFact(&_rangeFinderDistFact);
    _addFact(&_flightDistanceFact);
    _addFact(&_flightTimeFact);
    _addFact(&_distanceToHomeFact);
    _addFact(&_timeToHomeFact);
    _addFact(&_missionItemIndexFact);
    _addFact(&_headingToNextWPFact);
    _addFact(&_distanceToNextWPFact);
    _addFact(&_headingToHomeFact);
    _addFact(&_headingFromHomeFact);
    _addFact(&_headingFromGCSFact);
    _addFact(&_distanceToGCSFact);
    _addFact(&_hobbsFact);
    _addFact(&_throttlePctFact);
    _addFact(&_imuTempFact);
    _addFact(&_rcRSSIFact);

    // Hidden until a sender which fills in the setpoint fields says they are controlled
    _headingSetpointFact.setRawValue(qQNaN());
    _courseSetpointFact.setRawValue(qQNaN());
    _groundSpeedSetpointFact.setRawValue(qQNaN());
    _speedErrorFact.setRawValue(qQNaN());

    _hobbsFact.setRawValue(QStringLiteral("––––:––:––"));
    // Match the legacy sentinel so QML `rcRSSI > 0 && rcRSSI <= 100` checks read "unavailable"
    // until the first RC_CHANNELS message arrives.
    _rcRSSIFact.setRawValue(255);
}

void VehicleFactGroup::updateRCRSSI(uint8_t rssi)
{
    // 0 <= rssi <= 100 is the valid range; 255 (or anything > 100) means "unknown".
    if (rssi > 100) {
        if (_rcRSSIFact.rawValue().toUInt() != 255) {
            _rcRSSIFact.setRawValue(255);
        }
        return;
    }

    // Initialize the filter lazily so the first sample is taken verbatim.
    if (_rcRSSIStore == 255.0) {
        _rcRSSIStore = static_cast<double>(rssi);
    }

    // Low-pass filter to damp RSSI jitter.
    _rcRSSIStore = (_rcRSSIStore * 0.9) + (static_cast<double>(rssi) * 0.1);
    uint8_t filteredRSSI = static_cast<uint8_t>(std::ceil(_rcRSSIStore));
    if (_rcRSSIStore < 0.1) {
        filteredRSSI = 0;
    }

    if (_rcRSSIFact.rawValue().toUInt() != filteredRSSI) {
        _rcRSSIFact.setRawValue(filteredRSSI);
    }
}

void VehicleFactGroup::handleMessage(Vehicle* vehicle, const mavlink_message_t& message)
{
    switch (message.msgid) {
    case MAVLINK_MSG_ID_ATTITUDE:
        _handleAttitude(vehicle, message);
        break;
    case MAVLINK_MSG_ID_ATTITUDE_QUATERNION:
        _handleAttitudeQuaternion(vehicle, message);
        break;
    case MAVLINK_MSG_ID_ALTITUDE:
        _handleAltitude(message);
        break;
    case MAVLINK_MSG_ID_VFR_HUD:
        _handleVfrHud(message);
        break;
    case MAVLINK_MSG_ID_NAV_CONTROLLER_OUTPUT:
        _handleNavControllerOutput(message);
        break;
    case MAVLINK_MSG_ID_RAW_IMU:
        _handleRawImuTemp(message);
        break;
    case MAVLINK_MSG_ID_RANGEFINDER:
        _handleRangefinder(message);
        break;
    default:
        break;
    }
}

void VehicleFactGroup::_handleAttitudeWorker(double rollRadians, double pitchRadians, double yawRadians)
{
    double rollDegrees = QGC::limitAngleToPMPIf(rollRadians);
    double pitchDegrees = QGC::limitAngleToPMPIf(pitchRadians);
    double yawDegrees = QGC::limitAngleToPMPIf(yawRadians);

    rollDegrees = qRadiansToDegrees(rollDegrees);
    pitchDegrees = qRadiansToDegrees(pitchDegrees);
    yawDegrees = qRadiansToDegrees(yawDegrees);

    if (yawDegrees < 0.0) {
        yawDegrees += 360.0;
    }
    // truncate to integer so widget never displays 360
    yawDegrees = trunc(yawDegrees);

    roll()->setRawValue(rollDegrees);
    pitch()->setRawValue(pitchDegrees);
    heading()->setRawValue(yawDegrees);
}

void VehicleFactGroup::_handleAttitude(Vehicle* vehicle, const mavlink_message_t& message)
{
    if ((message.sysid != vehicle->id()) || (message.compid != vehicle->compId())) {
        return;
    }

    if (_receivingAttitudeQuaternion) {
        return;
    }

    mavlink_attitude_t attitude{};
    mavlink_msg_attitude_decode(&message, &attitude);

    _handleAttitudeWorker(attitude.roll, attitude.pitch, attitude.yaw);

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_handleAltitude(const mavlink_message_t& message)
{
    mavlink_altitude_t altitude{};
    mavlink_msg_altitude_decode(&message, &altitude);

    // Data from ALTITUDE message takes precedence over gps messages
    _altitudeMessageAvailable = true;
    altitudeRelative()->setRawValue(altitude.altitude_relative);
    altitudeAMSL()->setRawValue(altitude.altitude_amsl);

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_handleAttitudeQuaternion(Vehicle* vehicle, const mavlink_message_t& message)
{
    // only accept the attitude message from the vehicle's flight controller
    if ((message.sysid != vehicle->id()) || (message.compid != vehicle->compId())) {
        return;
    }

    _receivingAttitudeQuaternion = true;

    mavlink_attitude_quaternion_t attitudeQuaternion{};
    mavlink_msg_attitude_quaternion_decode(&message, &attitudeQuaternion);

    QQuaternion quat(attitudeQuaternion.q1, attitudeQuaternion.q2, attitudeQuaternion.q3, attitudeQuaternion.q4);
    QVector3D rates(attitudeQuaternion.rollspeed, attitudeQuaternion.pitchspeed, attitudeQuaternion.yawspeed);
    QQuaternion repr_offset(attitudeQuaternion.repr_offset_q[0], attitudeQuaternion.repr_offset_q[1], attitudeQuaternion.repr_offset_q[2], attitudeQuaternion.repr_offset_q[3]);

    // if repr_offset is valid, rotate attitude and rates
    if (repr_offset.length() >= 0.5f) {
        quat *= repr_offset;
        rates = repr_offset.conjugated() * rates;
    }

    float attRoll, attPitch, attYaw;
    float q[] = {quat.scalar(), quat.x(), quat.y(), quat.z()};
    mavlink_quaternion_to_euler(q, &attRoll, &attPitch, &attYaw);

    _handleAttitudeWorker(attRoll, attPitch, attYaw);

    rollRate()->setRawValue(qRadiansToDegrees(rates[0]));
    pitchRate()->setRawValue(qRadiansToDegrees(rates[1]));
    yawRate()->setRawValue(qRadiansToDegrees(rates[2]));

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_handleNavControllerOutput(const mavlink_message_t& message)
{
    mavlink_nav_controller_output_t navControllerOutput{};
    mavlink_msg_nav_controller_output_decode(&message, &navControllerOutput);

    xTrackError()->setRawValue(navControllerOutput.xtrack_error);
    distanceToNextWP()->setRawValue(navControllerOutput.wp_dist);

    const uint8_t flags = navControllerOutput.setpoint_flags;
    if (flags != 0) {
        _navControllerSetpointFlagsSeen = true;
    }

    if (_navControllerSetpointFlagsSeen) {
        _updateNavControllerSetpoints(flags, navControllerOutput.speed_type, navControllerOutput.nav_heading, navControllerOutput.nav_course, navControllerOutput.nav_alt,
                                      navControllerOutput.nav_speed, navControllerOutput.speed_error);
    } else {
        // A sender which predates the setpoint fields.
        // alt_error is setpoint minus current altitude. ArduCopterFirmwarePlugin::adjustIncomingMavlinkMessage flips
        // it for ArduCopter 4.7.0 through 4.7.3.
        altitudeTuningSetpoint()->setRawValue(_altitudeTuningFact.rawValue().toDouble() + navControllerOutput.alt_error);
        airSpeedSetpoint()->setRawValue(_airSpeedFact.rawValue().toDouble() - navControllerOutput.aspd_error);
    }

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_updateNavControllerSetpoints(uint8_t flags, uint8_t speedType, uint16_t navHeading, uint16_t navCourse, float navAlt, float navSpeed, float navSpeedError)
{
    // A setpoint without its flag is not being controlled, and is hidden rather than taken from the legacy fields:
    // nav_bearing is heading for some senders and course for others, alt_error may be stale, and aspd_error's units
    // depend on the sender (ArduPlane sends cm/s).
    const bool headingValid = (flags & NAV_CONTROLLER_SETPOINT_FLAGS_NAV_HEADING_VALID) != 0;
    headingSetpoint()->setRawValue(headingValid ? compassDegreesOrNaN(navHeading) : qQNaN());

    const bool courseValid = (flags & NAV_CONTROLLER_SETPOINT_FLAGS_NAV_COURSE_VALID) != 0;
    courseSetpoint()->setRawValue(courseValid ? compassDegreesOrNaN(navCourse) : qQNaN());

    // altitudeTuning is VFR_HUD.alt (AMSL) less the first VFR_HUD.alt, so the same offset puts the AMSL nav_alt in
    // altitudeTuning's frame: altitudeTuning + (nav_alt - VFR_HUD.alt). An altitude above terrain has no place in it.
    const bool altitudeValid =
        ((flags & NAV_CONTROLLER_SETPOINT_FLAGS_NAV_ALT_VALID) != 0) && ((flags & NAV_CONTROLLER_SETPOINT_FLAGS_ALTITUDE_ABOVE_TERRAIN) == 0) && !qIsNaN(_altitudeTuningOffset);
    altitudeTuningSetpoint()->setRawValue(altitudeValid ? static_cast<double>(navAlt) - _altitudeTuningOffset : qQNaN());

    // nav_speed is negative when reversing. A speed through water has no fact, and is not shown as a ground speed.
    // The setpoint is nav_speed itself, not the current speed plus speed_error.
    const bool speedValid = (flags & NAV_CONTROLLER_SETPOINT_FLAGS_NAV_SPEED_VALID) != 0;
    const bool airspeedValid = speedValid && ((speedType == NAV_CONTROLLER_SPEED_TYPE_EQUIVALENT_AIRSPEED) || (speedType == NAV_CONTROLLER_SPEED_TYPE_TRUE_AIRSPEED));
    const bool groundspeedValid = speedValid && (speedType == NAV_CONTROLLER_SPEED_TYPE_GROUNDSPEED);
    airSpeedSetpoint()->setRawValue(airspeedValid ? static_cast<double>(navSpeed) : qQNaN());
    groundSpeedSetpoint()->setRawValue(groundspeedValid ? static_cast<double>(navSpeed) : qQNaN());

    // nav_speed minus the current speed, of the setpoint's speed type (signed like nav_speed when reversing), which
    // NAV_SPEED_VALID also covers. The sender sends NaN if it does not know its current speed. aspd_error, which older
    // senders fill in their own units, is not used for it.
    speedError()->setRawValue(speedValid ? static_cast<double>(navSpeedError) : qQNaN());
}

void VehicleFactGroup::_handleVfrHud(const mavlink_message_t& message)
{
    mavlink_vfr_hud_t vfrHud{};
    mavlink_msg_vfr_hud_decode(&message, &vfrHud);

    airSpeed()->setRawValue(qIsNaN(vfrHud.airspeed) ? 0 : vfrHud.airspeed);
    groundSpeed()->setRawValue(qIsNaN(vfrHud.groundspeed) ? 0 : vfrHud.groundspeed);
    climbRate()->setRawValue(qIsNaN(vfrHud.climb) ? 0 : vfrHud.climb);
    throttlePct()->setRawValue(static_cast<int16_t>(vfrHud.throttle));
    if (qIsNaN(_altitudeTuningOffset)) {
        _altitudeTuningOffset = vfrHud.alt;
    }
    altitudeTuning()->setRawValue(vfrHud.alt - _altitudeTuningOffset);
    if (!qIsNaN(vfrHud.groundspeed) && !qIsNaN(_distanceToHomeFact.cookedValue().toDouble())) {
        timeToHome()->setRawValue(_distanceToHomeFact.cookedValue().toDouble() / vfrHud.groundspeed);
    }

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_handleRawImuTemp(const mavlink_message_t& message)
{
    mavlink_raw_imu_t imuRaw{};
    mavlink_msg_raw_imu_decode(&message, &imuRaw);

    imuTemp()->setRawValue((imuRaw.temperature == 0) ? 0 : (imuRaw.temperature * 0.01));

    _setTelemetryAvailable(true);
}

void VehicleFactGroup::_handleRangefinder(const mavlink_message_t& message)
{
    mavlink_rangefinder_t rangefinder{};
    mavlink_msg_rangefinder_decode(&message, &rangefinder);

    rangeFinderDist()->setRawValue(qIsNaN(rangefinder.distance) ? 0 : rangefinder.distance);

    _setTelemetryAvailable(true);
}
