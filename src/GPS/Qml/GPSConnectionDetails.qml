pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

import "GPSDuration.js" as Duration

ColumnLayout {
    id: root

    required property gpsReceiverDiagnostics diagnostics

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    visible: root.diagnostics.attempts > 0
    spacing: ScreenTools.defaultFontPixelHeight / 4

    QGCCheckBox {
        id: showDetails
        objectName: "gpsShowConnectionDetails"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Show connection details")
        onVisibleChanged: if (!visible) checked = false
    }

    GPSWrappingRow {
        objectName: "gpsConnectionAttempts"
        visible: showDetails.checked
        label: qsTr("Attempts")
        labelText: root.diagnostics.attempts.toString()
    }

    GPSWrappingRow {
        visible: showDetails.checked
        label: qsTr("Interruptions")
        labelText: root.diagnostics.interruptions.toString()
    }

    GPSWrappingRow {
        visible: showDetails.checked && root.diagnostics.detectionMs >= 0
        label: qsTr("Detection")
        labelText: qsTr("%1 ms").arg(root.diagnostics.detectionMs)
    }

    GPSWrappingRow {
        visible: showDetails.checked && root.diagnostics.configurationMs >= 0
        label: qsTr("Configuration")
        labelText: qsTr("%1 ms").arg(root.diagnostics.configurationMs)
    }

    GPSWrappingRow {
        visible: showDetails.checked && root.diagnostics.uptimeSeconds >= 0
        label: qsTr("Uptime")
        labelText: visible ? Duration.format(root.diagnostics.uptimeSeconds) : ""
    }

    GPSWrappingRow {
        objectName: "gpsLastMessageAge"
        visible: showDetails.checked && root.diagnostics.messageAgeSeconds >= 0
        label: qsTr("Last GNSS data")
        labelText: visible ? qsTr("%1 ago").arg(Duration.format(root.diagnostics.messageAgeSeconds)) : ""
    }

    GPSNoteLabel {
        visible: showDetails.checked && root.diagnostics.failures.length > 0
        text: qsTr("Recent failures")
    }

    GPSNoteLabel {
        objectName: "gpsConnectionFailures"
        visible: showDetails.checked && root.diagnostics.failures.length > 0
        text: root.diagnostics.failures.join("\n")
    }
}
