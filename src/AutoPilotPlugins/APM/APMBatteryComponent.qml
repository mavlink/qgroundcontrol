import QtQuick

import "APMBatteryRows.js" as BatteryRows

APMConfigRowsPage {
    objectNamePrefix: "battery"
    rowDefinitions: BatteryRows.batteryRows()
    filterLabels: [qsTr("All Batteries"), qsTr("In Use")]
    filteredSummary: qsTr("Showing %1 of %2 batteries.")
    allSummary: qsTr("Showing all %1 batteries.")
    showActiveOnly: true
    pageNote: qsTr("Low and critical battery levels are on the Failsafes page.")
}
