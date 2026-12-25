.pragma library

function safetyRows() {
    return [
        {
            id: "groundStationLoss",
            group: qsTr("Link Loss"),
            title: qsTr("Ground station loss"),
            description: qsTr("No heartbeat is received from the ground station."),
            activeWhen: [{ param: "GCS_FS_ACTION", op: "gt", value: 0 }],
            cells: [
                {
                    param: "GCS_FS_ACTION",
                    label: qsTr("Action"),
                    severity: { "0": "none", "1": "land", "2": "return" }
                },
                {
                    param: "GCS_FS_TIMEOUT",
                    label: qsTr("Timeout")
                }
            ]
        },
        {
            id: "receiverLoss",
            group: qsTr("Link Loss"),
            title: qsTr("RC receiver loss"),
            description: qsTr("The RC receiver stops sending updates."),
            activeWhen: [{ param: "AP_RX_LOSS", op: "gt", value: 0 }],
            cells: [
                {
                    param: "AP_RX_LOSS",
                    label: qsTr("Action"),
                    severity: { "0": "none", "1": "warning", "2": "land" }
                }
            ]
        },
        {
            id: "landing",
            group: qsTr("Landing"),
            title: qsTr("Automatic landing"),
            description: qsTr("Altitude and descent rate used by the autopilot during landing."),
            activeWhenAny: [
                [{ param: "GCS_FS_ACTION", op: "eq", value: 1 }],
                [{ param: "AP_RX_LOSS", op: "eq", value: 2 }],
                [
                    { param: "AP_MAX_DIST", op: "gt", value: 0 },
                    { param: "AP_FENCE_ACTION", op: "eq", value: 0 }
                ]
            ],
            cells: [
                {
                    param: "AP_LAND_ALT",
                    label: qsTr("Landing altitude")
                },
                {
                    param: "AP_LAND_RATE",
                    label: qsTr("Descent rate")
                }
            ]
        },
        {
            id: "geofence",
            group: qsTr("Navigation & Environment"),
            title: qsTr("Geofence"),
            description: qsTr("Maximum distance from home and the action taken when it is exceeded."),
            activeWhen: [{ param: "AP_MAX_DIST", op: "gt", value: 0 }],
            cells: [
                {
                    param: "AP_MAX_DIST",
                    label: qsTr("Maximum distance from home")
                },
                {
                    param: "AP_FENCE_ACTION",
                    label: qsTr("Action"),
                    severity: { "0": "land", "1": "return" }
                }
            ]
        }
    ]
}
