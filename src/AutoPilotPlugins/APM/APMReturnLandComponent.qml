import QtQuick

import "APMReturnLandRows.js" as ReturnLandRows

APMConfigRowsPage {
    objectNamePrefix: "returnLand"
    rowDefinitions: ReturnLandRows.returnLandRows()
    showFilter: false
}
