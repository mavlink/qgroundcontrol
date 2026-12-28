pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls

// The video of the primary stream or the UVC camera, fitted to the view, with grid lines and the telemetry overlay.
// Where it is asked to, it takes the presses on the video: it reports clicks, holds and drags, and a button or a
// double-click toggles full screen. Two fingers zoom the camera.
Item {
    id: root

    property bool useSmallFont: true
    /// Whether the view is on display: the main source plays into it only then, and otherwise into its tile.
    property bool shown: true
    /// Height covered at the top of the view, which the full screen button stays below.
    property real topInset: 0
    /// Width covered at the right of the view, which the full screen button stays clear of.
    property real rightInset: 0
    /// The camera whose zoom two fingers step: the active vehicle's current camera by default. Any object with the
    /// camera properties the view reads will do, as the tests' stand-ins.
    property var camera: root._activeVehicle && root._activeVehicle.cameraManager
                         ? root._activeVehicle.cameraManager.currentCameraInstance : null
    /// The manager whose video the view shows.
    property VideoManager videoManager: QGroundControl.videoManager
    /// Whether the video is shown: the picture, or why there is none. Presses and pinches are taken either way.
    property bool showVideo: true
    /// Whether the view takes the presses on the video, for clicks, drags and double-clicks.
    property bool interactive: false
    /// Whether a press held in place is reported with held(). It is a click otherwise.
    property bool reportsHolds: false
    /// false: the host shows its own full screen button, for instance beside widgets that cover the video.
    property bool showFullScreenButton: true

    /// Whether the main picture may be the vehicle's, whose camera and gimbal the user then points and zooms on it. Not
    /// the USB camera that took a stream's place; one that is the video source can be how the vehicle's video arrives.
    readonly property bool showsVehicleVideo: !(root.videoManager.isUvc && root.videoManager.isStreamSource)
    /// Size of the video fitted to the view: larger than the view where it is cropped, smaller where bars are beside it.
    readonly property real videoWidth: (root._ar > 0 && root._fillsView === (root._viewAr < root._ar)) ? root.height * root._ar : root.width
    readonly property real videoHeight: (root._ar > 0 && root._fillsView === (root._viewAr > root._ar)) ? root.width / root._ar : root.height

    readonly property VideoSettings _videoSettings: QGroundControl.settingsManager.videoSettings
    readonly property Vehicle _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property VideoStreamController _mainSource: root.videoManager.mainSource
    // A lost stream's last frame stays up, under a notice, while it reconnects.
    readonly property bool _streamLost: root._mainSource.reconnecting
    readonly property bool _hasPicture: root._mainSource.decoding || root._streamLost
    // The ratio of the picture shown: the one forced for the stream, else the video's own, known once its first frame
    // sets the output's implicit size. Until then the video fills the view.
    readonly property VideoStreamOutput _mainOutput: mainOutputLoader.item as VideoStreamOutput
    readonly property real _ar: root._mainOutput ? root._mainOutput.aspectRatio : 0
    readonly property real _viewAr: root.width / root.height
    // Whether the video is cropped to fill the view, instead of shown whole.
    readonly property bool _fillsView: root._videoSettings.videoFit.rawValue === VideoSettings.VideoFitFillWindow

    /// A click at @p x, @p y, reported once the double-click interval has passed without a second click.
    signal clicked(real x, real y)
    /// A press at @p x, @p y was held in place. It is neither a click nor a drag, whatever follows until its release.
    signal held(real x, real y)
    /// A drag began at @p x, @p y, where it was pressed.
    signal dragStarted(real x, real y)
    /// The drag is at @p x, @p y.
    signal dragMoved(real x, real y)
    /// The drag ended at @p x, @p y: where it was released, or where it began once a second finger made it a pinch.
    signal dragEnded(real x, real y)
    /// The full screen button was clicked.
    signal fullScreenToggled()

    // The grid lines span the fitted video, beyond the view where it crops.
    clip: true

    // Under the mouse area. With one finger down as the mouse area's press, a second one reaches it: the two pinch.
    CameraPinchZoom {
        id:             pinchZoom
        anchors.fill:   parent
        camera:         root.showsVehicleVideo ? root.camera : null
        heldFinger:     Qt.point(mouseArea.mouseX, mouseArea.mouseY)
        heldFingerDown: mouseArea.pressed

        onPinchingChanged: {
            if (pinchZoom.pinching) {
                mouseArea.pinchBegan()
            }
        }
    }

    // The video alone is hidden: a hidden item loses the presses it has, which the mouse area and the pinch keep.
    Item {
        anchors.fill:   parent
        visible:        root.showVideo

        NoVideoPlaceholder {
            anchors.fill:   parent
            useSmallFont:   root.useSmallFont
            videoManager:   root.videoManager
            visible:        !root._hasPicture
        }

        Rectangle {
            anchors.fill:   parent
            color:          "black"
            visible:        root._hasPicture

            Loader {
                id:             mainOutputLoader
                anchors.fill:   parent
                active:         root.shown

                sourceComponent: VideoStreamOutput {
                    objectName: "videoViewOutput"
                    stream:     root._mainSource
                    crop:       root._fillsView
                }
            }

            Item {
                id:                 videoContentArea
                width:              root.videoWidth
                height:             root.videoHeight
                anchors.centerIn:   parent

                VideoGridLines {
                    anchors.fill:   parent
                    visible:        root._videoSettings.gridLines.rawValue && !root.videoManager.fullScreen
                }
            }

            // The part of the fitted video that is on screen.
            Item {
                width:              Math.min(root.videoWidth, root.width)
                height:             Math.min(root.videoHeight, root.height)
                anchors.centerIn:   parent

                TelemetryOverlayText {
                    objectName:     "videoTelemetryOverlay"
                    text:           root.videoManager.telemetryOverlayText
                    useSmallFont:   root.useSmallFont
                }
            }

            VideoLossLabel {
                anchors.centerIn:   parent
                useSmallFont:       root.useSmallFont
                stream:             root._mainSource
            }
        }
    }

    MouseArea {
        id: mouseArea

        property real _pressX: 0
        property real _pressY: 0
        property bool _dragging: false
        property bool _doubleClicked: false
        // A second finger made the press a pinch, which is neither a click nor a drag.
        property bool _pinched: false
        // The press was reported as held.
        property bool _held: false
        readonly property real _dragThreshold: 10

        function pinchBegan() {
            mouseArea._pinched = true
            holdTimer.stop()
            if (mouseArea._dragging) {
                // The drag spans nothing: it ends where it began.
                root.dragEnded(mouseArea._pressX, mouseArea._pressY)
                mouseArea._dragging = false
            }
        }

        objectName:     "videoViewMouseArea"
        anchors.fill:   parent
        enabled:        root.interactive

        // Defer single-click handling so a double-click (fullscreen toggle) doesn't also
        // report an unintended click on its first click.
        Timer {
            id:         singleClickTimer
            objectName: "videoViewClickTimer"

            property real clickX: 0
            property real clickY: 0

            interval:   Qt.styleHints.mouseDoubleClickInterval
            repeat:     false

            onTriggered: root.clicked(singleClickTimer.clickX, singleClickTimer.clickY)
        }

        Timer {
            id: holdTimer
            objectName: "videoViewHoldTimer"
            interval: 500

            onTriggered: {
                if (root.reportsHolds) {
                    mouseArea._held = true
                    root.held(mouseArea._pressX, mouseArea._pressY)
                }
            }
        }

        onDoubleClicked: {
            // Fires on the second press of a double-click. The second release still emits
            // onReleased, so flag it to prevent re-arming the single-click timer.
            mouseArea._doubleClicked = true
            holdTimer.stop()
            singleClickTimer.stop()
            root.videoManager.fullScreen = !root.videoManager.fullScreen
        }

        onPressed: (mouse) => {
            mouseArea._pressX = mouse.x
            mouseArea._pressY = mouse.y
            mouseArea._dragging = false
            mouseArea._pinched = false
            mouseArea._held = false
            if (root.reportsHolds) {
                holdTimer.restart()
            }
            // Clear any stale flag (e.g. double-click followed by drag releases through the
            // drag branch without consuming it). Safe: pressed is emitted before doubleClicked.
            mouseArea._doubleClicked = false
        }

        onPositionChanged: (mouse) => {
            if (mouseArea._pinched || mouseArea._held) {
                return
            }
            if (!mouseArea._dragging
                    && (Math.abs(mouse.x - mouseArea._pressX) >= mouseArea._dragThreshold
                        || Math.abs(mouse.y - mouseArea._pressY) >= mouseArea._dragThreshold)) {
                mouseArea._dragging = true
                holdTimer.stop()
                root.dragStarted(mouseArea._pressX, mouseArea._pressY)
            }
            if (mouseArea._dragging) {
                root.dragMoved(mouse.x, mouse.y)
            }
        }

        onCanceled: {
            holdTimer.stop()
            if (mouseArea._dragging) {
                mouseArea._dragging = false
                root.dragEnded(mouseArea._pressX, mouseArea._pressY)
            }
        }

        onReleased: (mouse) => {
            holdTimer.stop()
            if (mouseArea._pinched || mouseArea._held) {
                return
            }
            if (mouseArea._dragging) {
                root.dragEnded(mouse.x, mouse.y)
            } else if (mouseArea._doubleClicked) {
                // Second release of a double-click - fullscreen toggle already handled
                mouseArea._doubleClicked = false
            } else {
                singleClickTimer.clickX = mouse.x
                singleClickTimer.clickY = mouse.y
                singleClickTimer.restart()
            }
            mouseArea._dragging = false
        }
    }

    PressHoldRing {
        objectName: "videoViewHoldRing"
        x: mouseArea._pressX - width / 2
        y: mouseArea._pressY - height / 2
        running: holdTimer.running
        duration: holdTimer.interval
    }

    // Over the mouse area, which would take its taps.
    VideoFullScreenButton {
        id: fullScreenButton

        objectName:     "videoViewFullScreenButton"
        x:              root.width - root.rightInset - ScreenTools.edgeMargin - fullScreenButton.width
        y:              root.topInset + ScreenTools.edgeMargin
        videoManager:   root.videoManager
        visible:        root.interactive && root.videoManager.hasVideo && root.showFullScreenButton
        onToggled:      root.fullScreenToggled()
    }
}
