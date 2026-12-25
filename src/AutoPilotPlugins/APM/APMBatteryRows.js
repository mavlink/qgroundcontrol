.pragma library

// Row definitions for APMBatteryComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// ArduPilot hides an instance's other parameters while its BATTn_MONITOR is Disabled, so a disabled battery row only
// shows its monitor.

var maxBatteries = 16

/// Parameter prefix of a 0-based battery instance: BATT_, BATT2_ to BATT9_, then BATTA_ to BATTG_
function batteryPrefix(index) {
    if (index === 0) {
        return "BATT_"
    }
    return "BATT" + batteryLabel(index) + "_"
}

/// Name ArduPilot gives a 0-based battery instance: 1 to 9, then A to G
function batteryLabel(index) {
    if (index <= 8) {
        return String(index + 1)
    }
    return String.fromCharCode(65 + index - 9)
}

// BATTn_MONITOR types read by the analog voltage and current inputs
var _analogVoltageTypes = [3, 4, 25]
var _analogCurrentTypes = [4, 25, 31]

function _monitorIsAny(monitorParam, types) {
    return types.map(type => [{ param: monitorParam, op: "eq", value: type }])
}

function _batteryRow(index) {
    var prefix = batteryPrefix(index)
    var monitor = prefix + "MONITOR"
    return {
        id: "battery" + batteryLabel(index), group: qsTr("Batteries"), title: qsTr("Battery %1").arg(batteryLabel(index)),
        batteryIndex: index,
        // The first battery stays in the In Use list, so a vehicle without a monitor still offers one to set up
        alwaysShown: index === 0,
        activeWhen: [{ param: monitor, op: "ne", value: 0 }],
        cells: [
            { param: monitor, label: qsTr("Monitor") },
            // ArduPilot adds the monitor's other parameters at the next boot
            { label: qsTr("Settings"), fixed: qsTr("Reboot to show this monitor's settings."),
              onlyIfMissing: prefix + "CAPACITY", showWhen: [{ param: monitor, op: "ne", value: 0 }] },
            { param: prefix + "CAPACITY", label: qsTr("Capacity") },
            { param: prefix + "VOLT_MULT", label: qsTr("Voltage multiplier"), calc: "voltageDivider",
              showWhenAny: _monitorIsAny(monitor, _analogVoltageTypes) },
            { param: prefix + "AMP_PERVLT", label: qsTr("Amps per volt"), calc: "ampsPerVolt",
              showWhenAny: _monitorIsAny(monitor, _analogCurrentTypes) },
            { param: prefix + "AMP_OFFSET", label: qsTr("Current offset"),
              showWhenAny: _monitorIsAny(monitor, _analogCurrentTypes) },
            { param: prefix + "SUM_MASK", label: qsTr("Batteries to sum"),
              showWhen: [{ param: monitor, op: "eq", value: 10 }] },
            { param: prefix + "ESC_MASK", label: qsTr("ESCs to read"),
              showWhen: [{ param: monitor, op: "eq", value: 9 }] }
        ]
    }
}

function batteryRows() {
    var rows = []
    for (var index = 0; index < maxBatteries; index++) {
        rows.push(_batteryRow(index))
    }
    return rows
}
