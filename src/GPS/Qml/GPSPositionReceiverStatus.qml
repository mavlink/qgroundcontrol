pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.GPS

Loader {
    id: root

    property GPSReceiver receiver: QGroundControl.gpsManager.positionReceiver
    property PositionReceiverSettings settings: QGroundControl.settingsManager.positionReceiverSettings
    property string heading: qsTr("Position Receiver Status")
    property bool showBorder: true

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    active: root.settings.enabled.rawValue
    visible: active

    sourceComponent: GPSReceiverStatus {
        objectName: "positionReceiverStatus"
        receiver: root.receiver
        heading: root.heading
        showBorder: root.showBorder
        showWhenDisconnected: true
        disconnectedText: qsTr("No position receiver connected.")

        GPSReceiverConnectButton {
            objectName: "positionReceiverConnectButton"
            receiver: root.receiver
        }

        GPSNoteLabel {
            visible: text.length > 0
            text: root.receiver.errorMessage
        }
    }
}
