import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/Common/ConfigRows.js" as ConfigRows
import "../../../../src/AutoPilotPlugins/APM/APMBatteryRows.js" as Rows

/// Tests the row definitions behind APMBatteryComponent.qml.
TestCase {
    name: "APMBatteryRowsTest"

    function _values(values) {
        return function (name) {
            return Object.prototype.hasOwnProperty.call(values, name) ? values[name] : undefined
        }
    }

    function _cell(row, param) {
        return row.cells.find(cell => cell.param === param)
    }

    function _cellShown(cell, values) {
        return ConfigRows.isRowActive({ activeWhen: cell.showWhen, activeWhenAny: cell.showWhenAny }, _values(values))
    }

    function test_batteryPrefixMatchesArduPilotNames_data() {
        return [
            { tag: "first", index: 0, prefix: "BATT_" },
            { tag: "second", index: 1, prefix: "BATT2_" },
            { tag: "ninth", index: 8, prefix: "BATT9_" },
            { tag: "tenth", index: 9, prefix: "BATTA_" },
            { tag: "last", index: 15, prefix: "BATTG_" }
        ]
    }

    function test_batteryPrefixMatchesArduPilotNames(data) {
        compare(Rows.batteryPrefix(data.index), data.prefix)
    }

    function test_rowPerInstance() {
        const rows = Rows.batteryRows()
        compare(rows.length, Rows.maxBatteries)
        compare(rows[1].batteryIndex, 1)
        verify(_cell(rows[1], "BATT2_MONITOR"))
    }

    function test_calibrationCellsFollowMonitorType_data() {
        return [
            { tag: "voltageOnlyVoltage", param: "BATT_VOLT_MULT", monitor: 3, shown: true },
            { tag: "voltageOnlyCurrent", param: "BATT_AMP_PERVLT", monitor: 3, shown: false },
            { tag: "voltageAndCurrent", param: "BATT_AMP_PERVLT", monitor: 4, shown: true },
            { tag: "currentOnlyVoltage", param: "BATT_VOLT_MULT", monitor: 31, shown: false },
            { tag: "currentOnlyOffset", param: "BATT_AMP_OFFSET", monitor: 31, shown: true },
            { tag: "droneCan", param: "BATT_VOLT_MULT", monitor: 8, shown: false },
            { tag: "escMask", param: "BATT_ESC_MASK", monitor: 9, shown: true },
            { tag: "sumMaskOnEsc", param: "BATT_SUM_MASK", monitor: 9, shown: false }
        ]
    }

    function test_calibrationCellsFollowMonitorType(data) {
        const cell = _cell(Rows.batteryRows()[0], data.param)
        verify(cell, "missing cell " + data.param)

        compare(_cellShown(cell, { BATT_MONITOR: data.monitor }), data.shown)
    }

    function _rebootCellShown(params, monitor) {
        const rows = ConfigRows.visibleRows([Rows.batteryRows()[0]], {}, name => params.indexOf(name) >= 0)
        const cell = rows[0].cells.find(cell => cell.fixed !== undefined)
        return cell !== undefined && _cellShown(cell, { BATT_MONITOR: monitor })
    }

    function test_rebootNoteOnlyWhileMonitorSettingsHidden_data() {
        return [
            { tag: "enabledBeforeReboot", params: ["BATT_MONITOR"], monitor: 4, shown: true },
            { tag: "enabledAfterReboot", params: ["BATT_MONITOR", "BATT_CAPACITY"], monitor: 4, shown: false },
            { tag: "disabled", params: ["BATT_MONITOR"], monitor: 0, shown: false }
        ]
    }

    function test_rebootNoteOnlyWhileMonitorSettingsHidden(data) {
        compare(_rebootCellShown(data.params, data.monitor), data.shown)
    }

    function test_calcCellsNameTheirBattery() {
        const row = Rows.batteryRows()[2]
        compare(row.batteryIndex, 2)
        compare(_cell(row, "BATT3_VOLT_MULT").calc, "voltageDivider")
        compare(_cell(row, "BATT3_AMP_PERVLT").calc, "ampsPerVolt")
    }
}
