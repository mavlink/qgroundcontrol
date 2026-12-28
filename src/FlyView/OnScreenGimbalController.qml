import QtQuick

import QGroundControl

// Points the active gimbal at a spot of the video, or moves it for as long as the user drags on the video.
Item {
    id: root

    /// Presses on the video choose the camera's target meanwhile.
    required property bool choosingTarget
    /// Size of the video fitted to this item, about its centre.
    required property real videoWidth
    required property real videoHeight
    /// The camera's stream that the video is of: null when no camera advertises it.
    required property QGCVideoStreamInfo streamInfo
    /// How the picture is turned clockwise, in degrees, and then mirrored as shown (VideoStreamController).
    required property int pictureRotation
    required property bool pictureMirrored

    /// Whether presses on the video move a gimbal.
    readonly property bool available: !!_gimbalController && !!_gimbalController.activeGimbal && !choosingTarget

    readonly property Vehicle _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _gimbalController: _activeVehicle ? _activeVehicle.gimbalController : null
    readonly property int _panDirection: pictureMirrored ? -1 : 1

    // The gimbal controller a drag moves, also while the drag stops it: the active vehicle may change meanwhile.
    property var _dragController: null
    // How often the end of the drag is still to be sent. The message has no acknowledgement and may get lost.
    property int _stopsLeft: 0
    property point _dragStart
    property point _dragCurrent

    function pointAt(mouseX, mouseY) {
        if (!available || videoWidth <= 0 || videoHeight <= 0) {
            return
        }
        const x = (mouseX - width / 2) / (videoWidth / 2)
        const y = (height / 2 - mouseY) / (videoHeight / 2)
        // Beside the picture, on the black bars.
        if (Math.abs(x) > 1 || Math.abs(y) > 1) {
            return
        }
        _gimbalController.pointAtPicture(x * _panDirection, y, streamInfo, pictureRotation % 180 !== 0)
    }

    function mouseDragStart(mouseX, mouseY) {
        if (!available) {
            return
        }
        _dragStart = Qt.point(mouseX, mouseY)
        _dragCurrent = _dragStart
        _dragController = _gimbalController
        _stopsLeft = 0
        dragTimer.start()
    }

    function mouseDragPositionChanged(mouseX, mouseY) {
        if (_stopsLeft === 0) {
            _dragCurrent = Qt.point(mouseX, mouseY)
        }
    }

    function mouseDragEnd() {
        if (dragTimer.running && _stopsLeft === 0) {
            _dragCurrent = _dragStart
            _stopsLeft = 3
            _sendDrag()
        }
    }

    function _sendDrag() {
        if (!_dragController || !_dragController.activeGimbal) {
            dragTimer.stop()
            return
        }
        const right = (_dragCurrent.x - _dragStart.x) / (width / 2)
        const up = (_dragStart.y - _dragCurrent.y) / (height / 2)
        _dragController.dragPicture(right * _panDirection, up)
        if (_stopsLeft > 0) {
            _stopsLeft--
            if (_stopsLeft === 0) {
                dragTimer.stop()
            }
        }
    }

    onAvailableChanged: {
        if (!available) {
            mouseDragEnd()
        }
    }

    on_GimbalControllerChanged: mouseDragEnd()

    Timer {
        id: dragTimer
        interval: 100
        repeat: true
        onTriggered: root._sendDrag()
    }

    Connections {
        target: root._dragController

        // The gimbal controller has stopped the former gimbal: the drag doesn't go on with the new one.
        function onActiveGimbalChanged() {
            dragTimer.stop()
        }

        // The prompt to take control of the gimbal opens over the video: the drag it interrupts doesn't go on behind it.
        function onShowAcquireGimbalControlPopup() {
            dragTimer.stop()
        }
    }
}
