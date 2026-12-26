import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Rounded panel behind the elements of a toolbar, inset from the edges of the item it fills.
/// The brand color at the left end fades out before the elements after the Q button.
Rectangle {
    id: root

    // Custom builds can set the color through the palette, where the default is fully transparent
    readonly property color _panelColor: _palette.toolbarBackground.a > 0 ? _palette.toolbarBackground : _palette.windowPanel

    readonly property var _palette: QGroundControl.globalPalette

    anchors.margins: ScreenTools.edgeMargin
    radius: ScreenTools.defaultBorderRadius
    border.width: 1
    border.color: _palette.borderSubtle

    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: root._palette.brandPrimary }
        GradientStop { position: root.width > 0 ? Math.min(ScreenTools.toolbarHeight / root.width, 1) : 1; color: root._panelColor }
    }
}
