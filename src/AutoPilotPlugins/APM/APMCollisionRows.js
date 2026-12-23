.pragma library

// Row definitions for APMCollisionComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// ArduPilot 4.7 renamed AVOID_ANGLE_MAX (cdeg) to AVOID_ANG_MAX (deg), so both have a cell.

var _avoidingVehicles = ["multiRotor", "rover", "sub"]

function collisionRows() {
    return [
        {
            id: "avoidance", group: qsTr("Obstacles"), title: qsTr("Avoidance"), vehicles: _avoidingVehicles,
            description: qsTr("Stops or slides along the fence and obstacles seen by proximity sensors."),
            activeWhen: [{ param: "AVOID_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "AVOID_ENABLE", label: qsTr("Avoid") },
                { param: "AVOID_BEHAVE", label: qsTr("Behavior") },
                { param: "AVOID_MARGIN", label: qsTr("Margin") },
                { param: "AVOID_DIST_MAX", label: qsTr("Distance in non-GPS modes") },
                { param: "AVOID_ANGLE_MAX", label: qsTr("Max lean in non-GPS modes") },
                { param: "AVOID_ANG_MAX", label: qsTr("Max lean in non-GPS modes") },
                { param: "AVOID_ALT_MIN", label: qsTr("Min. altitude"), note: qsTr("0 avoids at any height.") },
                { param: "AVOID_ACCEL_MAX", label: qsTr("Max acceleration"), note: qsTr("0 disables the limit.") },
                { param: "AVOID_BACKUP_SPD", label: qsTr("Back-away speed"), note: qsTr("0 disables backing away.") },
                { param: "AVOID_BACKZ_SPD", label: qsTr("Vertical back-away speed") },
                { param: "AVOID_BACKUP_DZ", label: qsTr("Back-away dead zone") }
            ]
        },
        {
            id: "proximity", group: qsTr("Obstacles"), title: qsTr("Proximity sensor"), vehicles: _avoidingVehicles,
            description: qsTr("360 degree sensor that finds the obstacles to avoid."),
            activeWhen: [{ param: "PRX1_TYPE", op: "ne", value: 0 }],
            cells: [
                { param: "PRX1_TYPE", label: qsTr("Type") },
                { param: "PRX1_ORIENT", label: qsTr("Orientation") },
                { param: "PRX1_YAW_CORR", label: qsTr("Yaw correction") },
                { param: "PRX1_MIN", label: qsTr("Min. range") },
                { param: "PRX1_MAX", label: qsTr("Max range") },
                { param: "PRX_FILT", label: qsTr("Filter cutoff") }
            ]
        },
        {
            id: "pathPlanning", group: qsTr("Obstacles"), title: qsTr("Path planning"), vehicles: ["multiRotor", "rover"],
            description: qsTr("Plans a path around obstacles and fences in Auto, Guided and RTL."),
            activeWhen: [{ param: "OA_TYPE", op: "ne", value: 0 }],
            cells: [
                { param: "OA_TYPE", label: qsTr("Planner") },
                { param: "OA_MARGIN_MAX", label: qsTr("Wide margin") },
                { param: "OA_BR_LOOKAHEAD", label: qsTr("Look ahead") },
                { param: "OA_DB_SIZE", label: qsTr("Obstacle database size") },
                { param: "OA_OPTIONS", label: qsTr("Options") }
            ]
        },

        {
            id: "traffic", group: qsTr("Traffic"), title: qsTr("Traffic avoidance"),
            description: qsTr("Avoids aircraft reported by an ADS-B receiver."),
            activeWhen: [{ param: "AVD_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "AVD_ENABLE", label: qsTr("Enable") },
                { param: "AVD_W_ACTION", label: qsTr("Warning action"), severity: { "0": "none", "1": "warning" } },
                { param: "AVD_F_ACTION", label: qsTr("Avoid action"),
                  severity: { "0": "none", "1": "warning", "2": "fallback", "3": "fallback", "4": "fallback", "5": "return", "6": "hold" } },
                { param: "AVD_F_DIST_XY", label: qsTr("Avoid distance") }
            ]
        }
    ]
}
