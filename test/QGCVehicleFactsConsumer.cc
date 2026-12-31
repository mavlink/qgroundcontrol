#include <QtCore/QCoreApplication>

#include "BatteryFactGroupListModel.h"
#include "MAVLinkLib.h"
#include "VehicleFactGroup.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLocalPositionSetpointFactGroup.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    VehicleFactGroup facts;
    VehicleLocalPositionSetpointFactGroup setpoint;
    if (facts.roll()->rawUnits() != QStringLiteral("deg") || setpoint.x()->rawUnits() != QStringLiteral("m")) {
        return 1;
    }

    VehicleGPSFactGroup gps;
    mavlink_gps_raw_int_t fix{};
    fix.satellites_visible = 12;
    mavlink_message_t message{};
    (void) mavlink_msg_gps_raw_int_encode(1, MAV_COMP_ID_AUTOPILOT1, &message, &fix);
    gps.handleMessage(nullptr, message);
    if (gps.count()->rawValue().toInt() != 12) {
        return 2;
    }

    BatteryFactGroupListModel batteries;
    for (const uint8_t id : {3, 1, 3}) {
        mavlink_battery_status_t status{};
        status.id = id;
        (void) mavlink_msg_battery_status_encode(1, MAV_COMP_ID_AUTOPILOT1, &message, &status);
        batteries.handleMessageForFactGroupCreation(facts, message);
    }
    if (batteries.count() != 2 || facts.getFactGroup(QStringLiteral("battery1")) != batteries.value<BatteryFactGroup*>(0) ||
        facts.getFactGroup(QStringLiteral("battery3")) != batteries.value<BatteryFactGroup*>(1)) {
        return 3;
    }
    return 0;
}
