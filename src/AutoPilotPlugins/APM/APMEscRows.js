.pragma library

// Row definitions for APMESCComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// QuadPlane names its VTOL motor parameters Q_M_ where the other vehicles use MOT_.

var _copterOrSub = ["multiRotor", "sub"]
// QuadPlane reports a VTOL vehicle type
var _plane = ["fixedWing", "vtol"]
var _rover = ["rover"]

/// Conditions that hold while param is one of the DShot output types, which Rover numbers one higher
function _dshotTypes(param, firstDShot) {
    var alternatives = []
    for (var type = firstDShot; type < firstDShot + 4; type++) {
        alternatives.push([{ param: param, op: "eq", value: type }])
    }
    return alternatives
}

function _dshotRow(id, vehicles, typeParam, firstDShot) {
    var dshot = _dshotTypes(typeParam, firstDShot)
    return {
        id: id, group: qsTr("Motor Output"), title: qsTr("DShot"), vehicles: vehicles,
        description: qsTr("Digital ESC protocol settings, used while the output type is DShot."),
        activeWhenAny: dshot,
        cells: [
            { param: "SERVO_DSHOT_ESC", label: qsTr("ESC type"), showWhenAny: dshot },
            { param: "SERVO_DSHOT_RATE", label: qsTr("Output rate"), showWhenAny: dshot }
        ]
    }
}

function _outputCells(prefix) {
    return [
        { param: prefix + "PWM_TYPE", label: qsTr("Output type") },
        { param: prefix + "PWM_MIN", label: qsTr("PWM min."), note: qsTr("0 uses RC3_MIN.") },
        { param: prefix + "PWM_MAX", label: qsTr("PWM max."), note: qsTr("0 uses RC3_MAX.") },
        { param: prefix + "SPIN_ARM", label: qsTr("Spin when armed"), numeric: true },
        { param: prefix + "SPIN_MIN", label: qsTr("Spin min."), numeric: true },
        { param: prefix + "SPIN_MAX", label: qsTr("Spin max."), numeric: true },
        { param: prefix + "IDLE_SEC", label: qsTr("Idle time after arming") }
    ]
}

function escRows() {
    return [
        {
            id: "output", group: qsTr("Motor Output"), title: qsTr("Output"), vehicles: [].concat(_copterOrSub, _rover),
            cells: _outputCells("MOT_")
        },
        {
            id: "vtolOutput", group: qsTr("Motor Output"), title: qsTr("VTOL motor output"), vehicles: _plane,
            cells: _outputCells("Q_M_")
        },
        _dshotRow("dshot", _copterOrSub, "MOT_PWM_TYPE", 4),
        _dshotRow("vtolDshot", _plane, "Q_M_PWM_TYPE", 4),
        _dshotRow("roverDshot", _rover, "MOT_PWM_TYPE", 5),
        {
            id: "vtolCalibration", group: qsTr("Calibration"), title: qsTr("VTOL ESC calibration"), vehicles: _plane,
            description: qsTr("Passes throttle straight to the VTOL motors in QStabilize while disarmed, for calibrating them. Set back to Disabled afterwards."),
            activeWhen: [{ param: "Q_ESC_CAL", op: "ne", value: 0 }],
            cells: [
                { param: "Q_ESC_CAL", label: qsTr("Calibration mode") }
            ]
        }
    ]
}
