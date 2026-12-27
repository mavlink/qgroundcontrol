import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VideoManager

/// The Video tab of CameraPanel: how the video is shown and the health of its sources
ColumnLayout {
    id: root

    /// The camera whose thermal view is set: null without a vehicle
    property var camera: null
    property VideoManager videoManager: QGroundControl.videoManager

    readonly property bool _thermalBlend: !!camera && camera.thermalMode === MavlinkCameraControlInterface.THERMAL_BLEND

    spacing: ScreenTools.defaultFontPixelHeight / 2

    VideoDisplaySettingsGroup {
        objectName: "cameraPanel_videoDisplay"
    }

    VideoSourceStats {
        Layout.fillWidth: true
        videoManager: root.videoManager
    }

    QGCGroupBox {
        heading: qsTr("Thermal View")
        // The thermal stream on display may belong to another camera of the vehicle than the current one.
        visible: root.videoManager.hasThermal && !!root.camera

        LabelledComboBox {
            Layout.fillWidth: true
            label: qsTr("Mode")
            model: [ qsTr("Off"), qsTr("Blend"), qsTr("Full"), qsTr("Picture In Picture") ]
            currentIndex: root.camera ? root.camera.thermalMode : 0
            onActivated: (index) => { root.camera.thermalMode = index }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelWidth
            visible: root._thermalBlend

            QGCLabel { text: qsTr("Blend Opacity") }

            QGCSlider {
                Layout.fillWidth: true
                from: 0
                to: 100
                value: root.camera ? root.camera.thermalOpacity : 0
                live: true
                onMoved: root.camera.thermalOpacity = value
            }
        }
    }

    RowLayout {
        spacing: ScreenTools.defaultFontPixelWidth

        QGCButton {
            objectName: "videoStreamRestartButton"
            text: qsTr("Restart Video")
            visible: root.videoManager.isStreamSource
            onClicked: root.videoManager.startVideo()
        }

        QGCButton {
            text: qsTr("All Video Settings")
            onClicked: {
                if (mainWindow.allowViewSwitch()) {
                    mainWindow.closeIndicatorDrawer()
                    mainWindow.showSettingsTool("Video")
                }
            }
        }
    }
}
