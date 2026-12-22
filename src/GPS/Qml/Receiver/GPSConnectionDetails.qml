pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

import "GPSDuration.js" as Duration

ColumnLayout {
    id: root

    required property GPSReceiver receiver
    readonly property gpsReceiverDiagnostics diagnostics: receiver.diagnostics
    readonly property GPSReceiverRecorder recorder: receiver.recorder

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    visible: root.diagnostics.attempts > 0 || root.recorder.active
    spacing: ScreenTools.defaultFontPixelHeight / 4

    component DurationRow: GPSWrappingRow {
        required property real seconds
        visible: seconds >= 0
        labelText: visible ? Duration.format(seconds) : ""
    }

    component ActionButton: QGCButton {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
    }

    QGCCheckBox {
        id: showDetails
        objectName: "gpsShowConnectionDetails"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Show connection details")
        visible: root.diagnostics.attempts > 0
        onVisibleChanged: if (!visible) checked = false
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: showDetails.checked
        spacing: root.spacing

        GPSWrappingRow {
            objectName: "gpsConnectionAttempts"
            label: qsTr("Attempts")
            labelText: root.diagnostics.attempts.toString()
        }

        GPSWrappingRow {
            label: qsTr("Interruptions")
            labelText: root.diagnostics.interruptions.toString()
        }

        GPSWrappingRow {
            visible: root.diagnostics.detectionMs >= 0
            label: qsTr("Detection")
            labelText: qsTr("%1 ms").arg(root.diagnostics.detectionMs)
        }

        GPSWrappingRow {
            visible: root.diagnostics.configurationMs >= 0
            label: qsTr("Configuration")
            labelText: qsTr("%1 ms").arg(root.diagnostics.configurationMs)
        }

        GPSWrappingRow {
            objectName: "gpsFirstFix"
            visible: root.diagnostics.firstFixMs >= 0
            label: qsTr("First fix")
            labelText: Duration.formatMs(root.diagnostics.firstFixMs)
        }

        DurationRow {
            label: qsTr("Uptime")
            seconds: root.diagnostics.uptimeSeconds
        }

        GPSWrappingRow {
            objectName: "gpsLastMessageAge"
            visible: root.diagnostics.messageAgeSeconds >= 0
            label: qsTr("Last GNSS data")
            labelText: visible ? qsTr("%1 ago").arg(Duration.format(root.diagnostics.messageAgeSeconds)) : ""
        }

        DurationRow {
            label: qsTr("Total connected")
            seconds: root.diagnostics.connectedSeconds
        }

        GPSWrappingRow {
            objectName: "gpsAvailability"
            visible: root.diagnostics.availabilityTenths >= 0
            label: qsTr("Availability")
            labelText: qsTr("%1%").arg((root.diagnostics.availabilityTenths / 10).toLocaleString(Qt.locale(), "f", 1))
        }

        GPSWrappingRow {
            visible: root.diagnostics.lastDisconnect.length > 0
            label: qsTr("Last disconnect")
            labelText: root.diagnostics.lastDisconnect
        }

        DurationRow {
            objectName: "gpsOutage"
            label: qsTr("Current outage")
            seconds: root.diagnostics.outageSeconds
        }

        GPSWrappingRow {
            objectName: "gpsRecovery"
            visible: root.diagnostics.recoveryMs >= 0
            label: qsTr("Recovery time")
            labelText: Duration.formatMs(root.diagnostics.recoveryMs)
        }

        GPSNoteLabel {
            visible: root.diagnostics.failures.length > 0
            text: qsTr("Recent failures")
        }

        GPSNoteLabel {
            objectName: "gpsConnectionFailures"
            visible: root.diagnostics.failures.length > 0
            text: root.diagnostics.failures.join("\n")
        }

        GPSNoteLabel {
            objectName: "gpsFailureGuidance"
            visible: text.length > 0
            text: root.diagnostics.guidance
        }

        ActionButton {
            objectName: "gpsCopyConnectionDetails"
            text: copied.running ? qsTr("Copied") : qsTr("Copy connection details")
            onClicked: {
                QGroundControl.copyToClipboard(root.receiver.connectionReport())
                copied.restart()
            }
            Timer { id: copied; interval: 2000 }
        }

        ActionButton {
            objectName: "gpsClearConnectionHistory"
            text: qsTr("Clear history")
            onClicked: root.receiver.clearConnectionHistory()
        }

        ActionButton {
            objectName: "gpsStartRecording"
            visible: !root.recorder.active
            text: qsTr("Record receiver data")
            onClicked: root.recorder.start(QGroundControl.settingsManager.appSettings.logSavePath)
        }

        GPSNoteLabel {
            visible: !root.recorder.active
            text: qsTr("The recording shows where the receiver is.")
        }

        GPSNoteLabel {
            objectName: "gpsRecordingSaved"
            visible: !root.recorder.active && root.recorder.filePath !== ""
            //: %1 is the path of a file
            text: qsTr("Saved to %1").arg(root.recorder.filePath)
            wrapMode: Text.WrapAnywhere
        }
    }

    GPSNoteLabel {
        objectName: "gpsRecordingProblem"
        visible: root.recorder.problem !== ""
        text: root.recorder.problem
        warning: true
    }

    // Shown without the details, so that a recording is not left running unnoticed.
    GPSNoteLabel {
        objectName: "gpsRecording"
        visible: root.recorder.active
        //: %1 is the path of a file
        text: qsTr("Recording receiver data to %1").arg(root.recorder.filePath)
        wrapMode: Text.WrapAnywhere
    }

    ActionButton {
        objectName: "gpsStopRecording"
        visible: root.recorder.active
        text: qsTr("Stop recording")
        onClicked: root.recorder.stop()
    }
}
