pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

QGCButton {
    id: root

    required property GPSReceiver receiver
    property bool pendingEdits: false
    readonly property bool _active: receiver.hasReceiver || receiver.reconnecting || receiver.diagnostics.retrySeconds >= 0

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    wrapMode: Text.Wrap
    focusPolicy: Qt.StrongFocus
    text: root._active ? qsTr("Disconnect") : qsTr("Connect")
    enabled: root._active || (!root.pendingEdits && root.receiver.canConnect)
    onClicked: {
        if (root._active) {
            root.receiver.disconnectReceiver()
        } else {
            root.receiver.connectReceiver()
        }
    }
}
