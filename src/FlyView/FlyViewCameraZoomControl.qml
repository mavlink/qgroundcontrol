pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Camera zoom: the camera-reported zoom level, then zoom in and zoom out buttons.
/// A tap on a button steps the zoom; a hold zooms continuously until released.
Row {
    id: root

    property var camera
    required property real buttonSize

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    component ZoomButton: Item {
        id: button

        required property int direction

        readonly property color _iconColor: mouseArea.pressed ? qgcPal.accent : qgcPal.textPrimary
        property bool _continuous: false

        function _stopContinuous() {
            if (button._continuous) {
                button._continuous = false
                if (root.camera) {
                    root.camera.stopZoom()
                }
            }
        }

        width: root.buttonSize
        height: root.buttonSize

        // A plus or a minus. Even sizes keep the bars sharp and centered on each other.
        Item {
            id: icon

            readonly property real _thickness: 2 * Math.max(1, Math.round(width * 0.075))

            anchors.centerIn: parent
            width: 2 * Math.round(root.buttonSize * 0.6 / 2)
            height: width

            Rectangle {
                anchors.centerIn: parent
                width: parent.width
                height: icon._thickness
                color: button._iconColor
            }

            Rectangle {
                anchors.centerIn: parent
                width: icon._thickness
                height: parent.height
                color: button._iconColor
                visible: button.direction > 0
            }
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

    ColumnLayout {
        anchors.verticalCenter: parent.verticalCenter
        width: ScreenTools.defaultFontPixelWidth * 5
        spacing: 0

        QGCLabel {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Zoom")
            font.pointSize: ScreenTools.smallFontPointSize
        }

        QGCLabel {
            objectName: "cameraZoomLevelLabel"
            Layout.alignment: Qt.AlignHCenter
            text: root.camera ? qsTr("%1%").arg(Math.round(root.camera.zoomLevel)) : ""
        }
    }

    ZoomButton {
        objectName: "cameraZoomInButton"
        direction: 1
    }

    ZoomButton {
        objectName: "cameraZoomOutButton"
        direction: -1
    }
}
