import QtQuick

import "APMPortsRows.js" as PortsRows

APMConfigRowsPage {
    objectNamePrefix: "ports"
    rowDefinitions: PortsRows.portsRows()
    filterLabels: [qsTr("All Ports"), qsTr("In Use")]
    filteredSummary: qsTr("Showing %1 of %2 ports.")
    allSummary: qsTr("Showing all %1 ports.")
    pageNote: qsTr("Port changes apply after a reboot. Which port is which connector depends on the flight controller.")
}
