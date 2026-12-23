import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/Common/ConfigRows.js" as ConfigRows
import "../../../../src/AutoPilotPlugins/APM/APMFailsafeRows.js" as Rows

/// Tests the row definitions and vehicle filtering behind APMFailsafesComponent.qml.
TestCase {
    name: "APMFailsafeRowsTest"

    readonly property var _vehicles: ({
        copter: { multiRotor: true },
        plane: { fixedWing: true },
        quadPlane: { vtol: true },
        rover: { rover: true },
        sub: { sub: true }
    })

    function _visibleRow(vehicle, id) {
        const rows = ConfigRows.visibleRows(Rows.failsafeRows(), _vehicles[vehicle], function (name) { return true })
        return rows.find(row => row.id === id)
    }

    function _values(values) {
        return function (name) {
            return Object.prototype.hasOwnProperty.call(values, name) ? values[name] : undefined
        }
    }

    // ArduPilot numbers the battery actions differently on each vehicle: 1 is Land on Copter and RTL on Plane
    function test_actionSeverityFollowsVehicle_data() {
        return [
            { tag: "copterLand", vehicle: "copter", row: "battery1", param: "BATT_FS_LOW_ACT", value: 1, severity: "land" },
            { tag: "planeReturn", vehicle: "plane", row: "battery1", param: "BATT_FS_LOW_ACT", value: 1, severity: "return" },
            { tag: "quadPlaneQLand", vehicle: "quadPlane", row: "battery1", param: "BATT_FS_CRT_ACT", value: 4, severity: "land" },
            { tag: "roverHold", vehicle: "rover", row: "battery2", param: "BATT2_FS_LOW_ACT", value: 2, severity: "hold" },
            { tag: "subDisarm", vehicle: "sub", row: "battery1", param: "BATT_FS_CRT_ACT", value: 2, severity: "terminate" },
            { tag: "copterFenceLand", vehicle: "copter", row: "geofence", param: "FENCE_ACTION", value: 2, severity: "land" },
            { tag: "roverFenceHold", vehicle: "rover", row: "geofence", param: "FENCE_ACTION", value: 2, severity: "hold" },
            { tag: "copterThrottleLand", vehicle: "copter", row: "rcLoss", param: "FS_THR_ENABLE", value: 3, severity: "land" },
            { tag: "subThrottleSurface", vehicle: "sub", row: "rcLoss", param: "FS_THR_ENABLE", value: 2, severity: "land" }
        ]
    }

    function test_actionSeverityFollowsVehicle(data) {
        const row = _visibleRow(data.vehicle, data.row)
        verify(row, "row not shown: " + data.row)
        const cells = row.cells.filter(cell => cell.param === data.param)
        compare(cells.length, 1, "one action cell per vehicle")

        compare(ConfigRows.actionSeverity(cells[0], data.value), data.severity)
    }

    function test_vehicleOnlyRows_data() {
        return [
            { tag: "subLeak", row: "leak", shownOn: ["sub"] },
            { tag: "copterDeadReckoning", row: "deadReckoning", shownOn: ["copter"] },
            { tag: "planeTransition", row: "transitionFailure", shownOn: ["plane", "quadPlane"] },
            { tag: "subPilotInput", row: "pilotInput", shownOn: ["sub"] }
        ]
    }

    function test_vehicleOnlyRows(data) {
        for (const vehicle in _vehicles) {
            compare(_visibleRow(vehicle, data.row) !== undefined, data.shownOn.indexOf(vehicle) >= 0, vehicle)
        }
    }

    function test_rowActivation_data() {
        return [
            { tag: "copterRcOff", row: "rcLoss", values: { FS_THR_ENABLE: 0 }, active: false },
            { tag: "copterRcOn", row: "rcLoss", values: { FS_THR_ENABLE: 1 }, active: true },
            { tag: "planeRcDetectOnly", row: "rcLoss", values: { THR_FAILSAFE: 2 }, active: false },
            { tag: "planeRcOn", row: "rcLoss", values: { THR_FAILSAFE: 1 }, active: true },
            { tag: "fenceOff", row: "geofence", values: { FENCE_ENABLE: 0, FENCE_AUTOENABLE: 0 }, active: false },
            { tag: "fenceAutoEnabled", row: "geofence", values: { FENCE_ENABLE: 0, FENCE_AUTOENABLE: 1 }, active: true },
            { tag: "fenceWithoutAutoEnable", row: "geofence", values: { FENCE_ENABLE: 1 }, active: true },
            { tag: "batteryDisabled", row: "battery1", values: { BATT_MONITOR: 0 }, active: false },
            { tag: "batteryEnabled", row: "battery1", values: { BATT_MONITOR: 4 }, active: true }
        ]
    }

    function test_rowActivation(data) {
        const row = Rows.failsafeRows().find(row => row.id === data.row)
        verify(row, "unknown row " + data.row)

        compare(ConfigRows.isRowActive(row, _values(data.values)), data.active)
    }
}
