pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

GPSButton {
    id: root

    required property GPSReceiver receiver
    property bool pendingEdits: false

    text: root.receiver.canDisconnect ? qsTr("Disconnect") : qsTr("Connect")
    enabled: root.receiver.canDisconnect || (!root.pendingEdits && root.receiver.canConnect)
    onClicked: {
        if (root.receiver.canDisconnect) {
            root.receiver.disconnectReceiver()
        } else {
            root.receiver.connectReceiver()
        }
    }
}
