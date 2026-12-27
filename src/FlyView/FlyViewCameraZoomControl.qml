pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Camera zoom for the full-size video: the camera-reported zoom level, then zoom in and zoom out buttons.
/// A tap on a button steps the zoom; a hold zooms continuously until released.
Row {
    id: root

    property var camera

    readonly property real _diameter: ScreenTools.defaultFontPixelHeight * 2.25

    spacing: ScreenTools.defaultFontPixelWidth / 2

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    component ZoomButton: Rectangle {
        id: button

        required property int direction
        required property string text

        property bool _continuous: false

        function _stopContinuous() {
            if (button._continuous) {
                button._continuous = false
                if (root.camera) {
                    root.camera.stopZoom()
                }
            }
        }

        width: root._diameter
        height: root._diameter
        radius: root._diameter / 2
        color: mouseArea.pressed ? qgcPal.accent : qgcPal.windowCard
        border.width: 1
        border.color: qgcPal.textSecondary

        QGCLabel {
            anchors.centerIn: parent
            text: button.text
            font.bold: true
            color: mouseArea.pressed ? qgcPal.accentText : qgcPal.textPrimary
        }

        MouseArea {
            id: mouseArea
            anchors.fill: parent

            // MouseArea emits no clicked after a press and hold, so a hold never steps as well
            onClicked: {
                if (root.camera) {
                    root.camera.stepZoom(button.direction)
                }
            }
            onPressAndHold: {
                if (root.camera) {
                    button._continuous = true
                    root.camera.startZoom(button.direction)
                }
            }
            onReleased: button._stopContinuous()
            onCanceled: button._stopContinuous()
        }
    }

    Column {
        anchors.verticalCenter: parent.verticalCenter
        width: ScreenTools.defaultFontPixelWidth * 5

        QGCLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Zoom")
            color: "white"
            style: Text.Outline
            styleColor: "black"
            font.pointSize: ScreenTools.smallFontPointSize
        }

        QGCLabel {
            objectName: "cameraZoomLevelLabel"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.camera ? qsTr("%1%").arg(Math.round(root.camera.zoomLevel)) : ""
            color: "white"
            style: Text.Outline
            styleColor: "black"
            font.bold: true
        }
    }

    ZoomButton {
        objectName: "cameraZoomInButton"
        direction: 1
        text: "+"
    }

    ZoomButton {
        objectName: "cameraZoomOutButton"
        direction: -1
        text: "\u2212"
    }
}
