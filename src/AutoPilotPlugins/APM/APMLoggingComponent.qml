import QtQuick

import "APMLoggingRows.js" as LoggingRows

APMConfigRowsPage {
    objectNamePrefix: "logging"
    rowDefinitions: LoggingRows.loggingRows()
    filterLabels: [qsTr("All"), qsTr("In Use")]
    pageNote: qsTr("Download logs from Analyze Tools > Onboard Logs.")
}
