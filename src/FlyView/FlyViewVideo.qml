import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VideoManager

/// The video in the Fly View's main view. Out of that, its source plays in a tile (FlyViewTiles).
Item {
    id: root

    /// Whether the video has the main view.
    property alias shown: videoStreaming.shown
    /// Height the Fly View toolbar covers at the top of the video.
    property real topInset: 0
    /// Width the Fly View's widgets cover at the top right of the video.
    property real rightInset: 0
    /// The manager whose video the view shows.
    property VideoManager videoManager: QGroundControl.videoManager
    /// VideoView's camera, which the user has track what they point at.
    property alias camera: videoStreaming.camera
    property alias showFullScreenButton: videoStreaming.showFullScreenButton
    /// Whether the user can choose the target of the vehicle's camera on the picture. The camera tracks in its main
    /// video: what is seen in a thermal picture beside that may be elsewhere in it, or not to be seen. A camera whose
    /// first stream is a thermal one has no other main video.
    readonly property bool canChooseTarget: videoStreaming.showsVehicleVideo
                                            && !(root._streamInfo && root._streamInfo.isThermal && root.camera && root.camera.currentStream > 0)

    readonly property QGCVideoStreamInfo _streamInfo: root.videoManager.mainSource.streamInfo

    signal fullScreenToggled()

    visible: root.shown

    //-- Video Streaming
    VideoView {
        id:                 videoStreaming
        anchors.fill:       parent
        useSmallFont:       false
        topInset:           root.topInset
        rightInset:         root.rightInset
        videoManager:       root.videoManager
        showVideo:          root.videoManager.isStreamSource || root.videoManager.isUvc
        interactive:        root.shown
        onFullScreenToggled: root.fullScreenToggled()

        reportsHolds:       videoStreaming.showsVehicleVideo && onScreenGimbalController.available
        onClicked: (x, y) => cameraTrackingController.mouseClicked(x, y)
        onHeld: (x, y) => onScreenGimbalController.pointAt(x, y)
        onDragStarted: (x, y) => {
            if (videoStreaming.showsVehicleVideo) {
                onScreenGimbalController.mouseDragStart(x, y)
            }
            cameraTrackingController.mouseDragStart(x, y)
        }
        onDragMoved: (x, y) => {
            onScreenGimbalController.mouseDragPositionChanged(x, y)
            cameraTrackingController.mouseDragPositionChanged(x, y)
        }
        onDragEnded: (x, y) => {
            onScreenGimbalController.mouseDragEnd()
            cameraTrackingController.mouseDragEnd(x, y)
        }
    }

    OnScreenGimbalController {
        id:                      onScreenGimbalController
        anchors.fill:            parent
        choosingTarget:          cameraTrackingController.choosing
        videoWidth:              videoStreaming.videoWidth
        videoHeight:             videoStreaming.videoHeight
        streamInfo:              root._streamInfo
        pictureRotation:         root.videoManager.mainSource.pictureRotation
        pictureMirrored:         root.videoManager.mainSource.pictureMirrored
    }

    OnScreenCameraTrackingController {
        id:                      cameraTrackingController
        anchors.fill:            parent
        camera:                  root.canChooseTarget ? videoStreaming.camera : null
        videoWidth:              videoStreaming.videoWidth
        videoHeight:             videoStreaming.videoHeight
        pictureRotation:         root.videoManager.mainSource.pictureRotation
        pictureMirrored:         root.videoManager.mainSource.pictureMirrored
    }

    ProximityRadarVideoView {
        anchors.fill:   parent
        vehicle:        QGroundControl.multiVehicleManager.activeVehicle
    }

    ObstacleDistanceOverlayVideo {
        id: obstacleDistance
        showText: true
    }
}
