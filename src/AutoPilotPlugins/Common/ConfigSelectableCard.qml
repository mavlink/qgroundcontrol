import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Clickable box for one choice of several, highlighted while selected. Children are shown on top of it, and the caller
/// sizes it and changes the selection.
Rectangle {
    id: control

    property bool selected: false

    signal clicked

    radius:         ScreenTools.defaultBorderRadius
    color:          selected ? qgcPal.accentSubtle : qgcPal.windowCard
    border.color:   selected || mouseArea.containsMouse ? qgcPal.accent : qgcPal.borderSubtle

    QGCPalette { id: qgcPal }

    MouseArea {
        id:             mouseArea
        anchors.fill:   parent
        hoverEnabled:   true
        onClicked:      control.clicked()
    }
}
