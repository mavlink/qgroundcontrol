import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VideoManager

/// The Video tab of CameraPanel: how the video is shown and the health of its sources
ColumnLayout {
    id: root

    property VideoManager videoManager: QGroundControl.videoManager

    spacing: ScreenTools.defaultFontPixelHeight / 2

    VideoDisplaySettingsGroup {
        objectName: "cameraPanel_videoDisplay"
    }

    VideoSourceStats {
        Layout.fillWidth: true
        videoManager: root.videoManager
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
