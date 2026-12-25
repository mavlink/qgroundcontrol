import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/Common/ConfigRows.js" as ConfigRows
import "../../../../src/AutoPilotPlugins/Betaflight/BetaflightSafetyRows.js" as SafetyRows

TestCase {
    name: "BetaflightSafetyRowsTest"

    function _row(id) {
        return SafetyRows.safetyRows().find(row => row.id === id)
    }

    function _values(values) {
        return function (name) {
            return Object.prototype.hasOwnProperty.call(values, name) ? values[name] : undefined
        }
    }

    function test_lossActivationFollowsAction_data() {
        return [
            { tag: "groundStationOff", row: "groundStationLoss", values: { GCS_FS_ACTION: 0 }, active: false },
            { tag: "groundStationAutoLand", row: "groundStationLoss", values: { GCS_FS_ACTION: 1 }, active: true },
            { tag: "receiverDisabled", row: "receiverLoss", values: { AP_RX_LOSS: 0 }, active: false },
            { tag: "receiverContinue", row: "receiverLoss", values: { AP_RX_LOSS: 1 }, active: true },
            { tag: "receiverLand", row: "receiverLoss", values: { AP_RX_LOSS: 2 }, active: true }
        ]
    }

    function test_lossActivationFollowsAction(data) {
        const row = _row(data.row)
        verify(row, "unknown row " + data.row)

        compare(ConfigRows.isRowActive(row, _values(data.values)), data.active)
    }

    function _cell(rowId, param) {
        const row = _row(rowId)
        return row ? row.cells.find(cell => cell.param === param) : null
    }

    function test_actionSeverity_data() {
        return [
            { tag: "gcsOff", row: "groundStationLoss", param: "GCS_FS_ACTION", value: 0, severity: "none" },
            { tag: "gcsLand", row: "groundStationLoss", param: "GCS_FS_ACTION", value: 1, severity: "land" },
            { tag: "gcsRescue", row: "groundStationLoss", param: "GCS_FS_ACTION", value: 2, severity: "return" },
            { tag: "receiverDisabled", row: "receiverLoss", param: "AP_RX_LOSS", value: 0, severity: "none" },
            { tag: "receiverContinue", row: "receiverLoss", param: "AP_RX_LOSS", value: 1, severity: "warning" },
            { tag: "receiverLand", row: "receiverLoss", param: "AP_RX_LOSS", value: 2, severity: "land" },
            { tag: "geofenceLand", row: "geofence", param: "AP_FENCE_ACTION", value: 0, severity: "land" },
            { tag: "geofenceReturn", row: "geofence", param: "AP_FENCE_ACTION", value: 1, severity: "return" }
        ]
    }

    function test_actionSeverity(data) {
        const cell = _cell(data.row, data.param)
        verify(cell, "missing action cell " + data.param)

        compare(ConfigRows.actionSeverity(cell, data.value), data.severity)
    }

    function test_geofenceActivationRequiresDistance() {
        const row = _row("geofence")

        verify(!ConfigRows.isRowActive(row, _values({ AP_MAX_DIST: 0 })))
        verify(ConfigRows.isRowActive(row, _values({ AP_MAX_DIST: 500 })))
    }

    function test_landingActivationRequiresLandAction() {
        const row = _row("landing")
        const inactive = { GCS_FS_ACTION: 0, AP_RX_LOSS: 0, AP_MAX_DIST: 500, AP_FENCE_ACTION: 1 }

        verify(!ConfigRows.isRowActive(row, _values(inactive)))
        verify(ConfigRows.isRowActive(row, _values({ GCS_FS_ACTION: 1 })))
        verify(ConfigRows.isRowActive(row, _values({ AP_RX_LOSS: 2 })))
        verify(ConfigRows.isRowActive(row, _values({ AP_MAX_DIST: 500, AP_FENCE_ACTION: 0 })))
    }
}
