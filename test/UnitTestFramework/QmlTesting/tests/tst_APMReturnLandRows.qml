import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/Common/ConfigRows.js" as ConfigRows
import "../../../../src/AutoPilotPlugins/APM/APMReturnLandRows.js" as Rows

/// Tests the row definitions and vehicle filtering behind APMReturnLandComponent.qml.
TestCase {
    name: "APMReturnLandRowsTest"

    function _exists(names) {
        return function (name) { return names.indexOf(name) >= 0 }
    }

    function _visibleParams(vehicle, params, rowId) {
        const row = ConfigRows.visibleRows(Rows.returnLandRows(), vehicle, _exists(params)).find(row => row.id === rowId)
        return row ? row.params : []
    }

    // ArduPilot 4.7 renamed and rescaled RTL_ALT (cm) to RTL_ALT_M (m), so the page shows whichever the vehicle has
    function test_renamedParamShowsOnlyTheVehiclesName_data() {
        return [
            { tag: "copter4.5", params: ["RTL_ALT", "LAND_SPEED"], row: "copterReturn", shown: ["RTL_ALT"] },
            { tag: "copter4.7", params: ["RTL_ALT_M", "LAND_SPD_MS"], row: "copterReturn", shown: ["RTL_ALT_M"] },
            { tag: "copterLand4.5", params: ["RTL_ALT", "LAND_SPEED"], row: "copterLand", shown: ["LAND_SPEED"] },
            { tag: "copterLand4.7", params: ["RTL_ALT_M", "LAND_SPD_MS"], row: "copterLand", shown: ["LAND_SPD_MS"] }
        ]
    }

    function test_renamedParamShowsOnlyTheVehiclesName(data) {
        compare(_visibleParams({ multiRotor: true }, data.params, data.row), data.shown)
    }

    // RTL_SPEED is cm/s on Copter before 4.7 and m/s on Rover, so each vehicle's row names it on its own
    function test_sharedNameStaysOnItsVehicle() {
        compare(_visibleParams({ rover: true }, ["RTL_SPEED"], "copterReturn"), [])
        compare(_visibleParams({ rover: true }, ["RTL_SPEED"], "roverReturn"), ["RTL_SPEED"])
    }

    function test_quadPlaneSeesPlaneRows() {
        compare(_visibleParams({ vtol: true }, ["RTL_ALTITUDE"], "planeReturn"), ["RTL_ALTITUDE"])
    }
}
