import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Tab on the edge of a panel which hides the panel and shows it again. The host places it: on the panel's inner edge,
/// and on the edge of the view while the panel is hidden.
Item {
    id: root

    /// Whether the panel is shown
    property bool expanded: true
    /// true: the panel is at the left edge of the view, with the tab on its right. false: the other way around
    property bool panelOnLeft: false
    /// true: arrows at the edge on a background that fades out away from it, for over a map or video. The tab takes
    /// clicks well beyond what it shows, for touch. false: a button
    property bool fading: false

    readonly property bool _pointsLeft: expanded === panelOnLeft
    readonly property real _buttonSize: ScreenTools.defaultFontPixelHeight * 2.2

    signal clicked()

    implicitWidth: fading ? Math.max(_buttonSize, ScreenTools.minTouchPixels) : buttonRect.width - (buttonRect.radius * 2)
    implicitHeight: fading ? implicitWidth : buttonRect.height
    clip: true

    QGCPalette { id: qgcPal }

    Rectangle {
        id: buttonRect
        // Styled like the plan panel's tab pills, with the side towards the panel tucked under it
        x: root.panelOnLeft ? -radius * 2 : 0
        width: root._buttonSize
        height: width
        radius: ScreenTools.defaultBorderRadius
        color: qgcPal.windowPanel
        border.width: 1
        border.color: qgcPal.borderSubtle
        visible: !root.fading

        QGCLabel {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: root.panelOnLeft ? buttonRect.radius : -buttonRect.radius
            text: root._pointsLeft ? "<" : ">"
            color: qgcPal.textPrimary
        }
    }

    Rectangle {
        id: fadingRect

        readonly property color _edgeColor: Qt.alpha(qgcPal.window, 0.6)
        readonly property color _clearColor: Qt.alpha(qgcPal.window, 0)

        x: root.panelOnLeft ? 0 : root.width - width
        width: arrows.width * 2
        height: root.height
        visible: root.fading
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: root.panelOnLeft ? fadingRect._edgeColor : fadingRect._clearColor }
            GradientStop { position: 1; color: root.panelOnLeft ? fadingRect._clearColor : fadingRect._edgeColor }
        }

        QGCLabel {
            id: arrows

            readonly property real _edgeMargin: ScreenTools.defaultFontPixelWidth / 4

            x: root.panelOnLeft ? _edgeMargin : parent.width - width - _edgeMargin
            anchors.verticalCenter: parent.verticalCenter
            text: root._pointsLeft ? "<<" : ">>"
            color: qgcPal.textPrimary
            // To stand out where the background is faint
            style: Text.Outline
            styleColor: qgcPal.window
        }
    }

    QGCMouseArea {
        anchors.fill: parent
        onClicked: root.clicked()
    }
}
