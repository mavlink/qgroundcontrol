import QtQuick

import "APMTuningRows.js" as TuningRows

APMConfigRowsPage {
    objectNamePrefix: "tuning"
    rowDefinitions: TuningRows.tuningRows()
    // Only the tuning knob row can be off, so there is little to filter
    showFilter: false
    pageNote: qsTr("Per-axis rate gains, with live response charts, are on the Tuning - Advanced page.")
}
