import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Provides UI for parameter download progress. This is overlayed on top of the FlyViewToolBar.

Item {
    id: control

    property var    _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle

    // Clear of the toolbar background's rounded corners
    readonly property real _inset: ScreenTools.edgeMargin + ScreenTools.defaultBorderRadius

    Rectangle {
        anchors.left:           parent.left
        anchors.leftMargin:     _inset
        anchors.bottom:         parent.bottom
        anchors.bottomMargin:   ScreenTools.edgeMargin
        height:                 control.height * 0.05
        width:                  _activeVehicle ? _activeVehicle.loadProgress * (parent.width - (_inset * 2)) : 0
        color:                  QGroundControl.globalPalette.colorGreen
    }
}
