pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Records what a receiver sends, and lists the recordings to delete them.
QGCGroupBox {
    id: root

    required property GPSReceiver receiver
    property string directory: QGroundControl.settingsManager.appSettings.logSavePath
    /// Either receiver may be recording to the folder.
    readonly property list<GPSReceiverRecorder> _recorders: [root.receiver.recorder, QGroundControl.gpsManager.receiver.recorder, QGroundControl.gpsManager.positionReceiver.recorder]
    /// Counts changes of the folder.
    property int _revision: 0
    readonly property list<string> _files: root._filesAt(root._revision)

    /// Newest first, as the names hold the time. Passing the revision makes a binding follow it.
    function _filesAt(revision: int): list<string> {
        return QGCFileDialogController.getFiles(root.directory, ["GNSS-*.gnss"]).reverse()
    }

    function _recording(file: string): bool {
        return root._recorders.some(recorder => recorder.active && recorder.filePath.endsWith(file))
    }

    function _remove(file: string) {
        const path = QGCFileDialogController.fullyQualifiedFilename(root.directory, file)
        QGCFileDialogController.deleteFile(path)
        root._revision++
        if (QGCFileDialogController.fileExists(path)) {
            QGroundControl.showMessageDialog(root, qsTr("Delete Recording"), qsTr("The recording could not be deleted."))
        }
    }

    heading: qsTr("Recordings")

    GPSReceiverRecording {
        recorder: root.receiver.recorder
    }

    GPSNoteLabel {
        objectName: "gpsRecordingFolder"
        //: %1 is the path of a folder
        text: root._files.length > 0 ? qsTr("Recordings in %1").arg(root.directory) : qsTr("No recordings in %1").arg(root.directory)
        wrapMode: Text.WrapAnywhere
    }

    Repeater {
        model: root._files

        RowLayout {
            id: row

            required property string modelData

            Layout.fillWidth: true

            QGCLabel {
                objectName: "gpsRecordingFile"
                Layout.fillWidth: true
                text: row.modelData
                elide: Text.ElideMiddle
            }

            GPSButton {
                objectName: "gpsDeleteRecording"
                Layout.fillWidth: false
                text: qsTr("Delete")
                enabled: !root._recording(row.modelData)
                onClicked: QGroundControl.showMessageDialog(root, qsTr("Delete Recording"), qsTr("Delete the recording “%1”?").arg(row.modelData), Dialog.Ok | Dialog.Cancel,
                    () => root._remove(row.modelData))
            }
        }
    }

    Repeater {
        model: root._recorders

        Item {
            id: watcher

            required property GPSReceiverRecorder modelData

            visible: false

            Connections {
                target: watcher.modelData

                function onChanged() { root._revision++ }
            }
        }
    }
}
