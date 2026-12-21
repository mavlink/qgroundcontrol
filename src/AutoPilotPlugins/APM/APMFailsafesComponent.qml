import QtQuick

import "APMFailsafeRows.js" as FailsafeRows

APMConfigRowsPage {
    objectNamePrefix: "failsafes"
    rowDefinitions: FailsafeRows.failsafeRows()
    filterLabels: [qsTr("All Failsafes"), qsTr("Active")]
    filteredSummary: qsTr("Showing %1 of %2 failsafes.")
    allSummary: qsTr("Showing all %1 failsafes.")
    showSeverityLegend: true
    pageNote: qsTr("Return actions use the settings on the Return & Land page.")
}
