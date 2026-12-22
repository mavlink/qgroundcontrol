pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

QGCButton {
    id: root

    required property GPSReceiver receiver
    property bool pendingEdits: false

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    wrapMode: Text.Wrap
    focusPolicy: Qt.StrongFocus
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
