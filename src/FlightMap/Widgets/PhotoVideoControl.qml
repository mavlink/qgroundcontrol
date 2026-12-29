import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VideoManager

Rectangle {
    id: photoVideoControl
    width: mainLayout.width + (_smallMargins * 2)
    height: mainLayout.height + (_smallMargins * 2)
    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.5)
    radius: _margins
    // With the strip, a camera that can only stream has nothing left here: the strip opens its stream settings
    readonly property bool available: _camera.canRecordVideo || _camera.canTakePhoto || (!cameraStripShown && (_camera.hasTracking || _camera.hasVideoStream))
    visible: available

    /// true: the Fly View's camera strip shows the camera's free storage and battery, opens its settings and has
    /// its tracking button, so these controls leave them out
    property bool cameraStripShown: false

    property real _margins: ScreenTools.defaultFontPixelHeight / 2
    property real _smallMargins: ScreenTools.defaultFontPixelWidth / 2
    property var _activeVehicle: globals.activeVehicle
    property var _cameraManager: _activeVehicle.cameraManager
    property var _camera: _cameraManager.currentCameraInstance
    property bool _cameraInPhotoMode: _camera.cameraMode === MavlinkCameraControlInterface.CAM_MODE_PHOTO || _camera.cameraMode === MavlinkCameraControlInterface.CAM_MODE_SURVEY
    property bool _cameraInVideoMode: !_cameraInPhotoMode
    property bool _videoCaptureIdle: _camera.captureVideoState === MavlinkCameraControlInterface.CaptureVideoStateIdle
    property bool _photoCaptureIdle: _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateIdle

    QGCPalette { id: qgcPal; colorGroupEnabled: enabled }

    DeadMouseArea { anchors.fill: parent }

    RowLayout {
        id: mainLayout
        anchors.margins: _smallMargins
        anchors.top: parent.top
        anchors.left: parent.left
        spacing: _margins

        ColumnLayout {
            spacing: _margins

            // Camera name
            QGCLabel {
                objectName: "photoVideoControl_cameraName"
                Layout.alignment: Qt.AlignHCenter
                text: _cameraManager.cameraLabels[_cameraManager.currentCamera] ?? ""
                visible: _cameraManager.cameras.count > 1
            }

            // Photo/Video Mode Selector, upright so that it is no wider than the capture buttons
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: ScreenTools.defaultFontPixelWidth * 5
                // The two buttons overlap a little: a third less space between their icons than if they just touched
                height: width * (2 - 1 / 6)
                color: "transparent"
                border.color: qgcPal.borderSubtle
                radius: width * 0.5
                visible: _camera.hasModes

                //-- Video Mode
                Rectangle {
                    objectName: "photoVideoControl_videoModeButton"
                    // The selected one on top, where the two overlap
                    z: _cameraInVideoMode ? 1 : 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    height: parent.width
                    color: _cameraInVideoMode ? qgcPal.window : "transparent"
                    radius: height * 0.5
                    anchors.top: parent.top
                    border.color: qgcPal.textPrimary
                    border.width: _cameraInPhotoMode ? 0 : 1

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/camera_video.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: _cameraInVideoMode ? qgcPal.colorGreen : qgcPal.textPrimary
                    }
                }

                //-- Photo Mode
                Rectangle {
                    objectName: "photoVideoControl_photoModeButton"
                    // The selected one on top, where the two overlap
                    z: _cameraInPhotoMode ? 1 : 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    height: parent.width
                    color: _cameraInPhotoMode ? qgcPal.window : "transparent"
                    radius: height * 0.5
                    anchors.bottom: parent.bottom
                    border.color: qgcPal.textPrimary
                    border.width: _cameraInPhotoMode ? 1 : 0

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/camera_photo.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: _cameraInPhotoMode ? qgcPal.colorGreen : qgcPal.textPrimary
                    }
                }

                // Each half of the selector, whichever button is drawn on top where they overlap
                MouseArea {
                    anchors.top: parent.top
                    width: parent.width
                    height: parent.height / 2
                    z: 2
                    enabled: _cameraInPhotoMode ? _photoCaptureIdle : true
                    onClicked: _camera.setCameraModeVideo()
                }

                MouseArea {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height / 2
                    z: 2
                    enabled: _cameraInVideoMode ? _videoCaptureIdle : true
                    onClicked: _camera.setCameraModePhoto()
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: _smallMargins / 2

                // Start/Stop Video button
                Rectangle {
                    id: videoCaptureButton
                    Layout.alignment: Qt.AlignHCenter
                    color: videoCaptureButtonPalette.windowCard
                    width: ScreenTools.defaultFontPixelWidth * 6
                    height: width
                    radius: width * 0.5
                    border.width: 1
                    border.color: videoCaptureButtonPalette.textSecondary
                    visible: (_camera.hasModes && _cameraInVideoMode) || (!_camera.hasModes && _camera.canRecordVideo)
                    enabled: _camera.captureVideoState !== MavlinkCameraControlInterface.CaptureVideoStateDisabled

                    QGCPalette { id: videoCaptureButtonPalette; colorGroupEnabled: videoCaptureButton.enabled }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        color: videoCaptureButtonPalette.textSecondary
                        width: parent.width * 0.75
                        height: width
                        radius: width * 0.5
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        width: parent.width * (_isCapturing ? 0.5 : 0.75)
                        height: width
                        radius: _isCapturing ? ScreenTools.defaultFontPixelWidth * 0.5 : width * 0.5
                        color: videoCaptureButtonPalette.videoCaptureButtonColor
                        border.width: 1
                        border.color: videoCaptureButtonPalette.textSecondary

                        property bool _isCapturing: _camera.captureVideoState === MavlinkCameraControlInterface.CaptureVideoStateCapturing
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: _camera.toggleVideoRecording()
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Video")
                    font.pointSize: ScreenTools.smallFontPointSize
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Record time
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    color: _videoCaptureIdle ? "transparent" : videoCaptureButtonPalette.videoCaptureButtonColor
                    Layout.preferredWidth: videoRecordTime.width + (_smallMargins * 2)
                    Layout.preferredHeight: videoRecordTime.height
                    radius: _smallMargins
                    visible: videoCaptureButton.visible

                    // Video record time
                    QGCLabel {
                        id: videoRecordTime
                        anchors.leftMargin: _smallMargins
                        anchors.left: parent.left
                        anchors.top: parent.top
                        text: _videoCaptureIdle ? "00:00" : _camera.recordTimeStr
                    }
                }

                Item {
                    Layout.alignment: Qt.AlignHCenter
                    width: 1
                    height: 1
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Take Photo button
                Rectangle {
                    id: photoCaptureButton
                    objectName: "photoVideoControl_photoCaptureButton"
                    Layout.alignment: Qt.AlignHCenter
                    color: photoCaptureButtonPalette.windowCard
                    width: ScreenTools.defaultFontPixelWidth * 6
                    height: width
                    radius: width * 0.5
                    border.width: 1
                    border.color: photoCaptureButtonPalette.textSecondary
                    visible: (_camera.hasModes && _cameraInPhotoMode) || (!_camera.hasModes && (_camera.hasVideoStream || _camera.canTakePhoto))
                    enabled: _camera.capturePhotosState !== MavlinkCameraControlInterface.CapturePhotosStateDisabled

                    QGCPalette { id: photoCaptureButtonPalette; colorGroupEnabled: photoCaptureButton.enabled }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        color: photoCaptureButtonPalette.textSecondary
                        width: parent.width * 0.75
                        height: width
                        radius: width * 0.5
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        width: parent.width * (_isCapturing ? 0.5 : 0.75)
                        height: width
                        radius: _isCapturing ? ScreenTools.defaultFontPixelWidth * 0.5 : width * 0.5
                        color: photoCaptureButtonPalette.photoCaptureButtonColor
                        border.width: 1
                        border.color: photoCaptureButtonPalette.textSecondary

                        property bool _isCapturing: _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingSinglePhoto ||
                                                        _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingMultiplePhotos
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (_camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingMultiplePhotos) {
                                _camera.stopTakePhoto()
                            } else if (_camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateIdle) {
                                _camera.takePhoto()
                            }
                        }
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Photo")
                    font.pointSize: ScreenTools.smallFontPointSize
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Capture count
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    color: _photoCaptureIdle ? "transparent" : photoCaptureButtonPalette.photoCaptureButtonColor
                    Layout.preferredWidth: photoCaptureCount.width + (_smallMargins * 2)
                    Layout.preferredHeight: photoCaptureCount.height
                    radius: _smallMargins
                    visible: photoCaptureButton.visible

                    // Photo capture count
                    QGCLabel {
                        id: photoCaptureCount
                        anchors.leftMargin: _smallMargins
                        anchors.left: parent.left
                        anchors.top: parent.top
                        // Four digits, more only past 9999
                        text: String(_activeVehicle ? _activeVehicle.cameraTriggerPoints.count : 0).padStart(4, "0")
                    }
                }
            }

            //-- Status Information
            ColumnLayout {
                id: statusInfo
                objectName: "photoVideoControl_statusInfo"

                // Not the labels' own visible: under a hidden parent it reads false, and the column would stay hidden.
                readonly property bool _storageReady: _camera.storageStatus === MavlinkCameraControlInterface.STORAGE_READY
                readonly property bool _batteryReported: _camera.batteryRemaining >= 0

                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                visible: !photoVideoControl.cameraStripShown && (_storageReady || _batteryReported)

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Free: ") + _camera.storageFreeStr
                    font.pointSize: ScreenTools.defaultFontPointSize
                    visible: statusInfo._storageReady
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Battery: ") + _camera.batteryRemainingStr
                    font.pointSize: ScreenTools.defaultFontPointSize
                    visible: statusInfo._batteryReported
                }
            }

            ColumnLayout {
                id: trackingControls
                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                visible: _camera.hasTracking && !photoVideoControl.cameraStripShown

                Rectangle {
                    objectName: "photoVideoControl_trackingButton"
                    Layout.alignment: Qt.AlignHCenter
                    color: {
                        switch (_camera.trackingState) {
                        case MavlinkCameraControlInterface.TRACKING_CHOOSING:
                            return qgcPal.accent
                        case MavlinkCameraControlInterface.TRACKING_ACTIVE:
                            return qgcPal.successIndicator
                        default:
                            return qgcPal.windowCard
                        }
                    }
                    Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 6
                    Layout.preferredHeight: Layout.preferredWidth
                    border.color: qgcPal.textPrimary
                    border.width: 3

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/TrackingIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: _camera.trackingState === MavlinkCameraControlInterface.TRACKING_OFF ? qgcPal.textPrimary : qgcPal.accentText
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: _camera.toggleTracking()
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Camera Tracking")
                    font.pointSize: ScreenTools.smallFontPointSize
                }
            }

            QGCColoredImage {
                id: settingsButton
                objectName: "photoVideoControl_settingsButton"
                Layout.alignment: Qt.AlignHCenter
                source: "/res/gear-black.svg"
                Layout.preferredHeight: ScreenTools.defaultFontPixelHeight * 1.5
                Layout.preferredWidth: Layout.preferredHeight
                sourceSize.height: Layout.preferredHeight
                color: qgcPal.textPrimary
                fillMode: Image.PreserveAspectFit
                visible: !photoVideoControl.cameraStripShown

                QGCMouseArea {
                    fillItem: parent
                    onClicked: mainWindow.showIndicatorDrawer(cameraPanelComponent, settingsButton)
                }
            }
        }

        Component {
            id: cameraPanelComponent

            CameraPanel { }
        }
    }
}
