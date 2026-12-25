.pragma library

// Row definitions for APMLoggingComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields

// LOG_BACKEND_TYPE bits
var _fileBackendBit = 0
var _mavlinkBackendBit = 1
var _blockBackendBit = 2

function loggingRows() {
    return [
        {
            id: "backends", group: qsTr("Logging"), title: qsTr("Backends"),
            description: qsTr("Where the log is written. Most boards log to a file on the SD card."),
            activeWhen: [{ param: "LOG_BACKEND_TYPE", op: "ne", value: 0 }],
            cells: [
                { param: "LOG_BACKEND_TYPE", label: qsTr("Backends") }
            ]
        },
        {
            id: "content", group: qsTr("Logging"), title: qsTr("Logged data"),
            description: qsTr("Message groups written to the log. More groups make larger logs."),
            cells: [
                { param: "LOG_BITMASK", label: qsTr("Data") }
            ]
        },
        {
            id: "disarmed", group: qsTr("Logging"), title: qsTr("While disarmed"),
            description: qsTr("Logging before arming helps find startup problems but makes large logs."),
            activeWhen: [{ param: "LOG_DISARMED", op: "ne", value: 0 }],
            cells: [
                { param: "LOG_DISARMED", label: qsTr("Log while disarmed") },
                { param: "LOG_DARM_RATEMAX", label: qsTr("Max rate while disarmed"), note: qsTr("0 uses each backend's limit."),
                  showWhen: [{ param: "LOG_DISARMED", op: "ne", value: 0 }] },
                { param: "LOG_FILE_DSRMROT", label: qsTr("New log on disarm") }
            ]
        },
        {
            id: "ekf", group: qsTr("Logging"), title: qsTr("EKF"),
            description: qsTr("Extra estimator data for diagnosing navigation problems."),
            cells: [
                { param: "LOG_REPLAY", label: qsTr("Replay data"), note: qsTr("Needs logging while disarmed.") },
                { param: "EK3_LOG_LEVEL", label: qsTr("EKF3 detail"), note: qsTr("0 logs everything, 3 turns EKF3 logging off.") }
            ]
        },

        {
            id: "file", group: qsTr("Backends"), title: qsTr("File"),
            description: qsTr("Log files on the SD card."),
            activeWhen: [{ param: "LOG_BACKEND_TYPE", op: "bitSet", value: _fileBackendBit }],
            cells: [
                { param: "LOG_FILE_RATEMAX", label: qsTr("Max rate"), note: qsTr("0 disables the limit.") },
                { param: "LOG_FILE_BUFSIZE", label: qsTr("Buffer size"), note: qsTr("Also used by the Block backend.") },
                { param: "LOG_MAX_FILES", label: qsTr("Max files") },
                { param: "LOG_FILE_MB_FREE", label: qsTr("Free space to keep"), note: qsTr("Old logs are deleted to keep this much space.") },
                { param: "LOG_FILE_TIMEOUT", label: qsTr("Write timeout") }
            ]
        },
        {
            id: "mavlink", group: qsTr("Backends"), title: qsTr("MAVLink"),
            description: qsTr("Streams the log over MAVLink to a companion computer or ground station."),
            activeWhen: [{ param: "LOG_BACKEND_TYPE", op: "bitSet", value: _mavlinkBackendBit }],
            cells: [
                { param: "LOG_MAV_RATEMAX", label: qsTr("Max rate"), note: qsTr("0 disables the limit.") },
                { param: "LOG_MAV_BUFSIZE", label: qsTr("Buffer size") }
            ]
        },
        {
            id: "block", group: qsTr("Backends"), title: qsTr("Block"),
            description: qsTr("Onboard flash, on boards with a dataflash chip."),
            activeWhen: [{ param: "LOG_BACKEND_TYPE", op: "bitSet", value: _blockBackendBit }],
            cells: [
                { param: "LOG_BLK_RATEMAX", label: qsTr("Max rate"), note: qsTr("0 disables the limit.") }
            ]
        }
    ]
}
