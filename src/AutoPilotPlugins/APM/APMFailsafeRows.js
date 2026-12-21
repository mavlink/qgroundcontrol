.pragma library
.import "APMBatteryRows.js" as BatteryRows

// Row definitions for APMFailsafesComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// ArduPilot numbers the same action differently on each vehicle, so an action parameter has one cell per vehicle,
// each with that vehicle's severity map. Renamed parameters have a cell for each name; only the one the vehicle has
// shows.

var _copter = ["multiRotor"]
// QuadPlane reports a VTOL vehicle type
var _plane = ["fixedWing", "vtol"]
var _rover = ["rover"]
var _sub = ["sub"]

var _batteryActions = {
    copter: { "0": "warning", "1": "land", "2": "return", "3": "return", "4": "return", "5": "terminate", "6": "return", "7": "land" },
    plane: { "0": "warning", "1": "return", "2": "land", "3": "terminate", "4": "land", "5": "terminate", "6": "land", "7": "return" },
    rover: { "0": "warning", "1": "return", "2": "hold", "3": "return", "4": "return", "5": "terminate", "6": "hold" },
    sub: { "0": "warning", "2": "terminate", "3": "land" }
}

var _fenceActions = {
    copter: { "0": "warning", "1": "return", "2": "land", "3": "return", "4": "land", "5": "return" },
    plane: { "0": "warning", "1": "return", "6": "fallback", "7": "fallback", "8": "land" },
    rover: { "0": "warning", "1": "return", "2": "hold", "3": "return", "4": "return", "5": "terminate", "6": "hold" },
    sub: { "0": "warning", "1": "return" }
}

// Rover's FS_ACTION, which its RC and GCS failsafes share
var _roverActions = { "0": "none", "1": "return", "2": "hold", "3": "return", "4": "return", "5": "terminate", "6": "hold" }

/// One cell per vehicle that has severities for the parameter, each showing only on that vehicle
function _actionCells(param, label, severities) {
    var cells = []
    var vehicles = { copter: _copter, plane: _plane, rover: _rover, sub: _sub }
    for (var vehicle in severities) {
        cells.push({ param: param, label: label, vehicles: vehicles[vehicle], severity: severities[vehicle] })
    }
    return cells
}

function _batteryRow(index) {
    var prefix = BatteryRows.batteryPrefix(index)
    return {
        id: "battery" + BatteryRows.batteryLabel(index), group: qsTr("Power"),
        title: qsTr("Battery %1").arg(BatteryRows.batteryLabel(index)),
        description: qsTr("Low, then critical, by voltage or used capacity. Set up the monitor on the Battery page."),
        activeWhen: [{ param: prefix + "MONITOR", op: "ne", value: 0 }],
        cells: [].concat(
            _actionCells(prefix + "FS_LOW_ACT", qsTr("Low action"), _batteryActions),
            _actionCells(prefix + "FS_CRT_ACT", qsTr("Critical action"), _batteryActions),
            [
                { param: prefix + "LOW_VOLT", label: qsTr("Low voltage"), note: qsTr("0 disables.") },
                { param: prefix + "CRT_VOLT", label: qsTr("Critical voltage"), note: qsTr("0 disables.") },
                { param: prefix + "LOW_MAH", label: qsTr("Low remaining capacity"), note: qsTr("0 disables.") },
                { param: prefix + "CRT_MAH", label: qsTr("Critical remaining capacity"), note: qsTr("0 disables.") },
                { param: prefix + "LOW_TIMER", label: qsTr("Low voltage time"),
                  note: qsTr("How long the voltage must stay low.") },
                { param: prefix + "FS_VOLTSRC", label: qsTr("Voltage source") },
                { param: prefix + "ARM_VOLT", label: qsTr("Min. voltage to arm"), note: qsTr("0 disables.") },
                { param: prefix + "ARM_MAH", label: qsTr("Min. capacity to arm"), note: qsTr("0 disables.") }
            ])
    }
}

function _batteryRows() {
    var rows = []
    for (var index = 0; index < BatteryRows.maxBatteries; index++) {
        rows.push(_batteryRow(index))
    }
    return rows
}

function failsafeRows() {
    return _batteryRows().concat([
        {
            id: "rcLoss", group: qsTr("Link Loss"), title: qsTr("RC loss"),
            description: qsTr("Receiver stops sending, or throttle drops below the failsafe PWM."),
            activeWhenAny: [
                [{ param: "FS_THR_ENABLE", op: "ne", value: 0 }],
                [{ param: "THR_FAILSAFE", op: "eq", value: 1 }]
            ],
            cells: [
                { param: "FS_THR_ENABLE", label: qsTr("Action"), vehicles: _copter,
                  severity: { "0": "none", "1": "return", "2": "return", "3": "land", "4": "return", "5": "return", "6": "return", "7": "land" } },
                { param: "FS_THR_ENABLE", label: qsTr("Enable"), vehicles: _rover },
                { param: "FS_THR_ENABLE", label: qsTr("Action"), vehicles: _sub,
                  severity: { "0": "none", "1": "hold", "2": "land" } },
                { param: "THR_FAILSAFE", label: qsTr("Enable"), vehicles: _plane,
                  note: qsTr("EnabledNoFailsafe detects the loss without acting on it.") },
                { param: "FS_ACTION", label: qsTr("Action"), vehicles: _rover, severity: _roverActions,
                  note: qsTr("Shared with GCS loss.") },
                { param: "FS_SHORT_ACTN", label: qsTr("Short action"), vehicles: _plane,
                  severity: { "0": "hold", "1": "hold", "2": "fallback", "3": "none", "4": "fallback" } },
                { param: "FS_SHORT_TIMEOUT", label: qsTr("Short timeout"), vehicles: _plane },
                { param: "FS_LONG_ACTN", label: qsTr("Long action"), vehicles: _plane,
                  severity: { "0": "none", "1": "return", "2": "land", "3": "terminate", "4": "fallback", "5": "land" } },
                { param: "FS_LONG_TIMEOUT", label: qsTr("Long timeout"), vehicles: _plane },
                { param: "FS_THR_VALUE", label: qsTr("Throttle failsafe PWM") },
                { param: "THR_FS_VALUE", label: qsTr("Throttle failsafe PWM"), vehicles: _plane },
                { param: "FS_TIMEOUT", label: qsTr("Timeout"), vehicles: _rover },
                { param: "RC_FS_TIMEOUT", label: qsTr("RC timeout"), vehicles: [].concat(_copter, _plane, _rover) }
            ]
        },
        {
            id: "gcsLoss", group: qsTr("Link Loss"), title: qsTr("Ground station loss"),
            description: qsTr("No MAVLink heartbeat from a ground station."),
            activeWhenAny: [
                [{ param: "FS_GCS_ENABLE", op: "ne", value: 0 }],
                [{ param: "FS_GCS_ENABL", op: "ne", value: 0 }]
            ],
            cells: [
                { param: "FS_GCS_ENABLE", label: qsTr("Action"), vehicles: _copter,
                  severity: { "0": "none", "1": "return", "2": "return", "3": "return", "4": "return", "5": "land", "6": "return", "7": "land" } },
                { param: "FS_GCS_ENABLE", label: qsTr("Enable"), vehicles: _rover },
                { param: "FS_GCS_ENABLE", label: qsTr("Action"), vehicles: _sub,
                  severity: { "0": "none", "1": "warning", "2": "terminate", "3": "hold", "4": "land" } },
                { param: "FS_GCS_ENABL", label: qsTr("Trigger"), vehicles: _plane,
                  note: qsTr("Acts with the long failsafe action and timeout.") },
                { param: "FS_ACTION", label: qsTr("Action"), vehicles: _rover, severity: _roverActions,
                  note: qsTr("Shared with RC loss.") },
                { param: "FS_GCS_TIMEOUT", label: qsTr("Timeout") }
            ]
        },
        {
            id: "pilotInput", group: qsTr("Link Loss"), title: qsTr("Pilot input loss"), vehicles: _sub,
            description: qsTr("No joystick input from the ground station."),
            activeWhen: [{ param: "FS_PILOT_INPUT", op: "ne", value: 0 }],
            cells: [
                { param: "FS_PILOT_INPUT", label: qsTr("Action"), severity: { "0": "none", "1": "warning", "2": "terminate" } },
                { param: "FS_PILOT_TIMEOUT", label: qsTr("Timeout") }
            ]
        },

        {
            id: "geofence", group: qsTr("Navigation"), title: qsTr("Geofence"),
            description: qsTr("Vehicle leaves the fence. Draw polygon and circle fences in Plan."),
            activeWhenAny: [
                [{ param: "FENCE_ENABLE", op: "ne", value: 0 }],
                [{ param: "FENCE_AUTOENABLE", op: "ne", value: 0 }]
            ],
            cells: [].concat(
                [
                    { param: "FENCE_ENABLE", label: qsTr("Enable") },
                    { param: "FENCE_AUTOENABLE", label: qsTr("Auto enable") }
                ],
                _actionCells("FENCE_ACTION", qsTr("Action"), _fenceActions),
                [
                    { param: "FENCE_TYPE", label: qsTr("Fence types") },
                    { param: "FENCE_ALT_MAX", label: qsTr("Max altitude") },
                    { param: "FENCE_ALT_MIN", label: qsTr("Min altitude") },
                    { param: "FENCE_RADIUS", label: qsTr("Circle radius") },
                    { param: "FENCE_MARGIN", label: qsTr("Margin") },
                    { param: "FENCE_MARGIN_XY", label: qsTr("Horizontal margin"), note: qsTr("0 uses the margin.") },
                    { param: "FENCE_RET_ALT", label: qsTr("Return altitude"), vehicles: _plane,
                      note: qsTr("0 uses halfway between the min and max altitude.") },
                    { param: "FENCE_RET_RALLY", label: qsTr("Return to"), vehicles: _plane },
                    { param: "FENCE_OPTIONS", label: qsTr("Options") }
                ])
        },
        {
            id: "ekf", group: qsTr("Navigation"), title: qsTr("Position estimate"), vehicles: _copter,
            description: qsTr("EKF position estimate variance stays above the threshold."),
            activeWhen: [{ param: "FS_EKF_THRESH", op: "gt", value: 0 }],
            cells: [
                { param: "FS_EKF_ACTION", label: qsTr("Action"), severity: { "0": "warning", "1": "land", "2": "fallback", "3": "land" } },
                { param: "FS_EKF_THRESH", label: qsTr("Threshold"), numeric: true, note: qsTr("0 disables. 0.8 is the default.") },
                { param: "FS_EKF_FILT", label: qsTr("Filter cutoff") }
            ]
        },
        {
            id: "ekfAction", group: qsTr("Navigation"), title: qsTr("Position estimate"), vehicles: [].concat(_rover, _sub),
            description: qsTr("EKF position estimate variance stays above the threshold."),
            activeWhen: [{ param: "FS_EKF_ACTION", op: "ne", value: 0 }],
            cells: [
                { param: "FS_EKF_ACTION", label: qsTr("Action"), vehicles: _rover, severity: { "0": "none", "1": "hold", "2": "warning" } },
                { param: "FS_EKF_ACTION", label: qsTr("Action"), vehicles: _sub, severity: { "0": "none", "1": "warning", "2": "terminate" } },
                { param: "FS_EKF_THRESH", label: qsTr("Threshold"), numeric: true, note: qsTr("0.8 is the default.") }
            ]
        },
        {
            id: "deadReckoning", group: qsTr("Navigation"), title: qsTr("Dead reckoning"), vehicles: _copter,
            description: qsTr("Position comes only from dead reckoning, after losing GPS."),
            activeWhen: [{ param: "FS_DR_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "FS_DR_ENABLE", label: qsTr("Action"),
                  severity: { "0": "none", "1": "land", "2": "return", "3": "return", "4": "return", "6": "return" } },
                { param: "FS_DR_TIMEOUT", label: qsTr("Timeout") }
            ]
        },
        {
            id: "terrain", group: qsTr("Navigation"), title: qsTr("Terrain data loss"), vehicles: _sub,
            description: qsTr("Rangefinder or terrain data lost in Surftrak mode."),
            cells: [
                { param: "FS_TERRAIN_ENAB", label: qsTr("Action"), severity: { "0": "terminate", "1": "hold", "2": "land" } }
            ]
        },

        {
            id: "crash", group: qsTr("Vehicle Health"), title: qsTr("Crash"),
            description: qsTr("Vehicle has crashed or stopped moving under power."),
            activeWhen: [{ param: "FS_CRASH_CHECK", op: "ne", value: 0 }],
            cells: _actionCells("FS_CRASH_CHECK", qsTr("Action"), {
                copter: { "0": "none", "1": "terminate" },
                rover: { "0": "none", "1": "hold", "2": "terminate" },
                sub: { "0": "none", "1": "warning", "2": "terminate" }
            })
        },
        {
            id: "vibration", group: qsTr("Vehicle Health"), title: qsTr("High vibration"), vehicles: _copter,
            description: qsTr("Switches to an altitude estimate that tolerates vibration."),
            activeWhen: [{ param: "FS_VIBE_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "FS_VIBE_ENABLE", label: qsTr("Enable"), severity: { "0": "none", "1": "fallback" } }
            ]
        },
        {
            id: "transitionFailure", group: qsTr("Vehicle Health"), title: qsTr("VTOL transition failure"), vehicles: _plane,
            description: qsTr("Transition to forward flight takes longer than the limit."),
            activeWhen: [{ param: "Q_TRANS_FAIL", op: "gt", value: 0 }],
            cells: [
                { param: "Q_TRANS_FAIL", label: qsTr("Time limit"), note: qsTr("0 disables.") },
                { param: "Q_TRANS_FAIL_ACT", label: qsTr("Action"), severity: { "-1": "warning", "0": "land", "1": "return" } }
            ]
        },
        {
            id: "leak", group: qsTr("Vehicle Health"), title: qsTr("Leak"), vehicles: _sub,
            description: qsTr("Leak detector reports water."),
            activeWhen: [{ param: "FS_LEAK_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "FS_LEAK_ENABLE", label: qsTr("Action"), severity: { "0": "none", "1": "warning", "2": "land" } },
                { param: "LEAK1_PIN", label: qsTr("Detector pin") },
                { param: "LEAK1_LOGIC", label: qsTr("Reading when dry") }
            ]
        },
        {
            id: "internalPressure", group: qsTr("Vehicle Health"), title: qsTr("Internal pressure"), vehicles: _sub,
            description: qsTr("Pressure inside the enclosure exceeds the limit."),
            warnOnly: true,
            activeWhen: [{ param: "FS_PRESS_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "FS_PRESS_ENABLE", label: qsTr("Action"), severity: { "0": "none", "1": "warning" } },
                { param: "FS_PRESS_MAX", label: qsTr("Limit") }
            ]
        },
        {
            id: "internalTemperature", group: qsTr("Vehicle Health"), title: qsTr("Internal temperature"), vehicles: _sub,
            description: qsTr("Temperature inside the enclosure exceeds the limit."),
            warnOnly: true,
            activeWhen: [{ param: "FS_TEMP_ENABLE", op: "ne", value: 0 }],
            cells: [
                { param: "FS_TEMP_ENABLE", label: qsTr("Action"), severity: { "0": "none", "1": "warning" } },
                { param: "FS_TEMP_MAX", label: qsTr("Limit") }
            ]
        },

        {
            id: "options", group: qsTr("Failsafe Behavior"), title: qsTr("Exceptions"),
            description: qsTr("Cases where a failsafe lets the vehicle carry on."),
            cells: [
                { param: "FS_OPTIONS", label: qsTr("Continue when") }
            ]
        },

        {
            id: "armingChecks", group: qsTr("Arming"), title: qsTr("Pre-arm checks"),
            description: qsTr("Checks that must pass before the vehicle arms."),
            cells: [
                { param: "ARMING_CHECK", label: qsTr("Checks to run"), note: qsTr("All runs every check.") },
                { param: "ARMING_SKIPCHK", label: qsTr("Checks to skip"), note: qsTr("None set runs every check.") },
                { param: "ARMING_MIS_ITEMS", label: qsTr("Required mission items") }
            ]
        },
        {
            id: "armingRequirements", group: qsTr("Arming"), title: qsTr("Arming"),
            description: qsTr("How and when the vehicle can arm."),
            cells: [
                { param: "ARMING_REQUIRE", label: qsTr("Require arming") },
                { param: "ARMING_NEED_LOC", label: qsTr("Require location") },
                { param: "ARMING_RUDDER", label: qsTr("Arm with rudder") }
            ]
        }
    ])
}
