import QtQuick

import "APMCollisionRows.js" as CollisionRows

APMConfigRowsPage {
    objectNamePrefix: "collision"
    rowDefinitions: CollisionRows.collisionRows()
    filterLabels: [qsTr("All"), qsTr("Enabled")]
    filteredSummary: qsTr("Showing %1 of %2 features.")
    allSummary: qsTr("Showing all %1 features.")
    pageNote: qsTr("Geofence breach actions are on the Failsafes page.")
}
