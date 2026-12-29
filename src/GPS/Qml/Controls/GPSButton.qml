import QtQuick
import QtQuick.Layouts

import QGroundControl.Controls

/// Button that fills its row, wraps its text and can be reached with the Tab key.
QGCButton {
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    wrapMode: Text.Wrap
    focusPolicy: Qt.StrongFocus
}
