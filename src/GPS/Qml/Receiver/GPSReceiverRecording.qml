pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Starts and stops recording what a receiver sends. A running recording always shows, so that it is not left running
/// unnoticed.
ColumnLayout {
    id: root

    required property GPSReceiverRecorder recorder
    /// Offers to start a recording, and shows where the last one is.
    property bool offered: true

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 4
    visible: root.offered || root.recorder.active || root.recorder.problem !== ""

    component ActionButton: QGCButton {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
    }

    ActionButton {
        objectName: "gpsStartRecording"
        visible: root.offered && !root.recorder.active
        text: qsTr("Record receiver data")
        onClicked: root.recorder.start(QGroundControl.settingsManager.appSettings.logSavePath)
    }

    GPSNoteLabel {
        visible: root.offered && !root.recorder.active
        text: qsTr("The recording shows where the receiver is.")
    }

    GPSNoteLabel {
        objectName: "gpsRecordingSaved"
        visible: root.offered && !root.recorder.active && root.recorder.filePath !== ""
        //: %1 is the path of a file
        text: qsTr("Saved to %1").arg(root.recorder.filePath)
        wrapMode: Text.WrapAnywhere
    }

    GPSNoteLabel {
        objectName: "gpsRecordingProblem"
        visible: root.recorder.problem !== ""
        text: root.recorder.problem
        warning: true
    }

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
