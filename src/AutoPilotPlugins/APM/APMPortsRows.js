.pragma library

// Row definitions for APMPortsComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields

var maxSerialPorts = 10

function _serialRow(port) {
    var prefix = "SERIAL" + port + "_"
    var cells = [
        { param: prefix + "PROTOCOL", label: qsTr("Protocol") },
        { param: prefix + "BAUD", label: qsTr("Baud rate"), baudRate: true }
    ]
    // The console port has no options
    if (port > 0) {
        cells.push({ param: prefix + "OPTIONS", label: qsTr("Options"),
                     showWhen: [{ param: prefix + "PROTOCOL", op: "ne", value: -1 }] })
    }
    return {
        id: "serial" + port, group: qsTr("Serial Ports"), title: qsTr("Serial %1").arg(port),
        description: port === 0 ? qsTr("USB on most boards.") : "",
        activeWhen: [{ param: prefix + "PROTOCOL", op: "ne", value: -1 }],
        cells: cells
    }
}

function portsRows() {
    var rows = []
    for (var port = 0; port < maxSerialPorts; port++) {
        rows.push(_serialRow(port))
    }
    return rows
}
