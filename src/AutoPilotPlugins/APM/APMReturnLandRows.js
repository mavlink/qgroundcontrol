.pragma library

// Row definitions for APMReturnLandComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// ArduPilot 4.7 renamed and rescaled many of these (RTL_ALT in cm became RTL_ALT_M in m), so each has a cell for
// both names; only the one the vehicle has shows.

var _copter = ["multiRotor"]
// QuadPlane reports a VTOL vehicle type
var _plane = ["fixedWing", "vtol"]
var _rover = ["rover"]

function returnLandRows() {
    return [
        {
            id: "copterReturn", group: qsTr("Return"), title: qsTr("Return"), vehicles: _copter,
            description: qsTr("Climbs to the return altitude, then flies home."),
            cells: [
                { param: "RTL_ALT", label: qsTr("Return altitude"), note: qsTr("0 returns at the current altitude.") },
                { param: "RTL_ALT_M", label: qsTr("Return altitude"), note: qsTr("0 returns at the current altitude.") },
                { param: "RTL_ALT_TYPE", label: qsTr("Altitude above") },
                { param: "RTL_CLIMB_MIN", label: qsTr("Min. climb") },
                { param: "RTL_CLIMB_MIN_M", label: qsTr("Min. climb") },
                { param: "RTL_CONE_SLOPE", label: qsTr("Cone slope"), numeric: true,
                  note: qsTr("Lowers the return altitude near home. 0 disables.") },
                { param: "RTL_SPEED", label: qsTr("Speed"), note: qsTr("0 uses the waypoint speed.") },
                { param: "RTL_SPEED_MS", label: qsTr("Speed"), note: qsTr("0 uses the waypoint speed.") },
                { param: "RTL_OPTIONS", label: qsTr("Options") }
            ]
        },
        {
            id: "copterArrival", group: qsTr("Return"), title: qsTr("At home"), vehicles: _copter,
            description: qsTr("Loiters above home, then lands or holds at the final altitude."),
            cells: [
                { param: "RTL_LOIT_TIME", label: qsTr("Loiter time") },
                { param: "RTL_ALT_FINAL", label: qsTr("Final altitude"), note: qsTr("0 lands.") },
                { param: "RTL_ALT_FINAL_M", label: qsTr("Final altitude"), note: qsTr("0 lands.") }
            ]
        },
        {
            id: "planeReturn", group: qsTr("Return"), title: qsTr("Return"), vehicles: _plane,
            description: qsTr("Flies home at the return altitude and loiters, or lands with a landing sequence."),
            cells: [
                { param: "RTL_ALTITUDE", label: qsTr("Return altitude"), note: qsTr("-1 returns at the current altitude.") },
                { param: "RTL_CLIMB_MIN", label: qsTr("Min. climb") },
                { param: "RTL_RADIUS", label: qsTr("Loiter radius"),
                  note: qsTr("0 uses the waypoint loiter radius. Negative loiters counter-clockwise.") },
                { param: "RTL_AUTOLAND", label: qsTr("Auto land") }
            ]
        },
        {
            id: "vtolReturn", group: qsTr("Return"), title: qsTr("VTOL return"), vehicles: _plane,
            description: qsTr("QuadPlane return: flies home and lands vertically."),
            activeWhen: [{ param: "Q_RTL_MODE", op: "ne", value: 0 }],
            cells: [
                { param: "Q_RTL_MODE", label: qsTr("VTOL return mode") },
                { param: "Q_RTL_ALT", label: qsTr("QRTL altitude") },
                { param: "Q_RTL_ALT_MIN", label: qsTr("QRTL min. altitude") }
            ]
        },
        {
            id: "roverReturn", group: qsTr("Return"), title: qsTr("Return"), vehicles: _rover,
            description: qsTr("Drives home, then holds."),
            cells: [
                { param: "RTL_SPEED", label: qsTr("Speed"), note: qsTr("0 uses the cruise speed.") },
                { param: "WP_RADIUS", label: qsTr("Arrival radius") }
            ]
        },
        {
            id: "smartReturn", group: qsTr("Return"), title: qsTr("Smart return"), vehicles: [].concat(_copter, _rover),
            description: qsTr("SmartRTL retraces the path it came by."),
            cells: [
                { param: "SRTL_POINTS", label: qsTr("Path points"), note: qsTr("0 disables SmartRTL.") },
                { param: "SRTL_ACCURACY", label: qsTr("Accuracy") },
                { param: "SRTL_OPTIONS", label: qsTr("Options") }
            ]
        },

        {
            id: "copterLand", group: qsTr("Landing"), title: qsTr("Landing"), vehicles: _copter,
            cells: [
                { param: "LAND_SPEED", label: qsTr("Final descent speed") },
                { param: "LAND_SPD_MS", label: qsTr("Final descent speed") },
                { param: "LAND_SPEED_HIGH", label: qsTr("Descent speed"), note: qsTr("0 uses the waypoint descent speed.") },
                { param: "LAND_SPD_HIGH_MS", label: qsTr("Descent speed"), note: qsTr("0 uses the waypoint descent speed.") },
                { param: "LAND_ALT_LOW", label: qsTr("Final descent from") },
                { param: "LAND_ALT_LOW_M", label: qsTr("Final descent from") },
                { param: "LAND_REPOSITION", label: qsTr("Pilot repositioning") }
            ]
        },
        {
            id: "planeLand", group: qsTr("Landing"), title: qsTr("Landing"), vehicles: _plane,
            cells: [
                { param: "LAND_TYPE", label: qsTr("Landing type") },
                { param: "LAND_PF_ALT", label: qsTr("Pre-flare altitude") },
                { param: "LAND_FLARE_ALT", label: qsTr("Flare altitude") },
                { param: "LAND_FLARE_SEC", label: qsTr("Flare time") },
                { param: "LAND_ABORT_THR", label: qsTr("Throttle aborts") },
                { param: "LAND_OPTIONS", label: qsTr("Options") }
            ]
        },
        {
            id: "vtolLand", group: qsTr("Landing"), title: qsTr("VTOL landing"), vehicles: _plane,
            cells: [
                { param: "Q_LAND_FINAL_ALT", label: qsTr("Final descent from") },
                { param: "Q_LAND_FINAL_SPD", label: qsTr("Final descent speed") }
            ]
        }
    ]
}
