.pragma library

// Row definitions for APMFlightBehaviorComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml
// fields. ArduPilot 4.7 renamed and rescaled most of these on Copter (cm/s to m/s, cdeg to deg), so each has a cell
// for both names; only the one the vehicle has shows. Sub kept some of the old names.

function flightBehaviorRows() {
    return [
        {
            id: "lean", group: qsTr("Manual Flight"), title: qsTr("Lean angle"),
            cells: [
                { param: "ANGLE_MAX", label: qsTr("Max lean angle") },
                { param: "ATC_ANGLE_MAX", label: qsTr("Max lean angle") },
                { param: "LOIT_ANG_MAX", label: qsTr("Loiter lean angle"), note: qsTr("0 uses the max lean angle.") }
            ]
        },
        {
            id: "pilotVertical", group: qsTr("Manual Flight"), title: qsTr("Climb and descent"),
            description: qsTr("Stick limits in the altitude-holding modes."),
            cells: [
                { param: "PILOT_SPEED_UP", label: qsTr("Max climb speed") },
                { param: "PILOT_SPD_UP", label: qsTr("Max climb speed") },
                { param: "PILOT_SPEED_DN", label: qsTr("Max descent speed"), note: qsTr("0 uses the climb speed.") },
                { param: "PILOT_SPD_DN", label: qsTr("Max descent speed"), note: qsTr("0 uses the climb speed.") },
                { param: "PILOT_ACCEL_Z", label: qsTr("Vertical acceleration") },
                { param: "PILOT_ACC_Z", label: qsTr("Vertical acceleration") },
                { param: "PILOT_TKOFF_ALT", label: qsTr("Takeoff altitude"), note: qsTr("Climb on takeoff before the stick takes over.") },
                { param: "PILOT_TKO_ALT_M", label: qsTr("Takeoff altitude"), note: qsTr("Climb on takeoff before the stick takes over.") },
                { param: "PILOT_THR_BHV", label: qsTr("Throttle stick") }
            ]
        },
        {
            id: "pilotYaw", group: qsTr("Manual Flight"), title: qsTr("Yaw"),
            cells: [
                { param: "PILOT_Y_RATE", label: qsTr("Max yaw rate") },
                { param: "PILOT_Y_EXPO", label: qsTr("Yaw expo"), numeric: true, note: qsTr("0 disables.") }
            ]
        },
        {
            id: "loiter", group: qsTr("Manual Flight"), title: qsTr("Loiter"),
            cells: [
                { param: "LOIT_SPEED", label: qsTr("Max speed") },
                { param: "LOIT_SPEED_MS", label: qsTr("Max speed") },
                { param: "LOIT_ACC_MAX", label: qsTr("Max acceleration") },
                { param: "LOIT_ACC_MAX_M", label: qsTr("Max acceleration") },
                { param: "LOIT_BRK_ACCEL", label: qsTr("Braking acceleration") },
                { param: "LOIT_BRK_ACC_M", label: qsTr("Braking acceleration") },
                { param: "LOIT_BRK_DELAY", label: qsTr("Brake delay") },
                { param: "LOIT_OPTIONS", label: qsTr("Options") }
            ]
        },

        {
            id: "waypoints", group: qsTr("Missions"), title: qsTr("Waypoint navigation"),
            description: qsTr("Defaults for Auto and Guided. A mission can change the speed."),
            cells: [
                { param: "WPNAV_SPEED", label: qsTr("Speed") },
                { param: "WP_SPD", label: qsTr("Speed") },
                { param: "WPNAV_SPEED_UP", label: qsTr("Climb speed") },
                { param: "WP_SPD_UP", label: qsTr("Climb speed") },
                { param: "WPNAV_SPEED_DN", label: qsTr("Descent speed") },
                { param: "WP_SPD_DN", label: qsTr("Descent speed") },
                { param: "WPNAV_ACCEL", label: qsTr("Acceleration") },
                { param: "WP_ACC", label: qsTr("Acceleration") },
                { param: "WPNAV_RADIUS", label: qsTr("Arrival radius") },
                { param: "WP_RADIUS_M", label: qsTr("Arrival radius") },
                { param: "WP_YAW_BEHAVIOR", label: qsTr("Yaw") }
            ]
        }
    ]
}
