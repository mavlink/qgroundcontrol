import QtQuick

import QGroundControl
import QGroundControl.Controls

// Once asked to, has the camera track what the user clicks or drags a rectangle around on its video, and marks what it
// tracks. The camera's positions are fractions of the picture as it sends it, which may be shown turned or mirrored.
Item {
    id: root

    required property var camera
    /// Size of the video fitted to this item, about its centre.
    required property real videoWidth
    required property real videoHeight
    /// How the picture is turned clockwise, in degrees, and then mirrored as shown (VideoStreamController).
    required property int pictureRotation
    required property bool pictureMirrored

    /// Whether the next click or drag on the video chooses the target.
    readonly property bool choosing: !!root.camera && root.camera.trackingState === MavlinkCameraControlInterface.TRACKING_CHOOSING

    // Where a drag began and where it is, in this item's coordinates.
    property point _dragStart
    property point _dragCurrent
    property bool _dragging: false

    readonly property bool _canTrackPoint: root.choosing && root.camera.supportsTrackingPoint
    readonly property bool _canTrackRect: root.choosing && root.camera.supportsTrackingRect
    readonly property bool _trackingActive: !!root.camera && root.camera.trackingImageIsActive
    readonly property bool _isPoint: root._trackingActive && root.camera.trackingImageIsPoint
    readonly property bool _hasPicture: root.videoWidth > 0 && root.videoHeight > 0
    // Letterbox margins, negative where the view crops the video.
    readonly property real _marginH: (root.width - root.videoWidth) / 2
    readonly property real _marginV: (root.height - root.videoHeight) / 2
    // On screen, the width of the picture as the camera sends it: a tracked point's radius is a fraction of it.
    readonly property real _cameraPictureWidth: (root.pictureRotation % 180) !== 0 ? root.videoHeight : root.videoWidth
    // What the camera tracks, in this item's coordinates.
    readonly property rect _trackedRect: {
        if (!root._trackingActive) {
            return Qt.rect(0, 0, 0, 0)
        }
        if (root._isPoint) {
            const center = root._fromCamera(root.camera.trackingImagePoint)
            const radius = root._cameraPictureWidth * root.camera.trackingImageRadius
            return Qt.rect(center.x - radius, center.y - radius, radius * 2, radius * 2)
        }
        const tracked = root.camera.trackingImageRect
        return root._rectBetween(root._fromCamera(Qt.point(tracked.x, tracked.y)),
                                 root._fromCamera(Qt.point(tracked.x + tracked.width, tracked.y + tracked.height)))
    }

    function mouseClicked(mouseX, mouseY) {
        if (!root._canTrackPoint || !root._hasPicture) {
            return
        }
        const point = root._toCamera(Qt.point(mouseX, mouseY))
        // Beside the picture, on the black bars.
        if (point.x < 0 || point.x > 1 || point.y < 0 || point.y > 1) {
            return
        }
        const pointRadius = 20
        root.camera.startTrackingPoint(point, Math.min(pointRadius / root._cameraPictureWidth, 1.0))
    }

    function mouseDragStart(mouseX, mouseY) {
        if (!root._canTrackRect) {
            return
        }
        root._dragStart = Qt.point(mouseX, mouseY)
        root._dragCurrent = root._dragStart
        root._dragging = true
    }

    function mouseDragPositionChanged(mouseX, mouseY) {
        if (root._dragging) {
            root._dragCurrent = Qt.point(mouseX, mouseY)
        }
    }

    function mouseDragEnd(mouseX, mouseY) {
        const dragged = root._dragging
        root._dragging = false
        if (!dragged || !root._canTrackRect || !root._hasPicture) {
            return
        }
        // The part of the rectangle that is on the picture.
        const clamped = (point) => Qt.point(Math.max(Math.min(point.x, 1.0), 0.0), Math.max(Math.min(point.y, 1.0), 0.0))
        const selected = root._rectBetween(clamped(root._toCamera(root._dragStart)),
                                           clamped(root._toCamera(Qt.point(mouseX, mouseY))))
        // Ignore degenerate rectangles (e.g. mostly-horizontal/vertical drags)
        if (selected.width >= 0.01 && selected.height >= 0.01) {
            root.camera.startTrackingRect(selected)
        }
    }

    function _rectBetween(a, b) {
        return Qt.rect(Math.min(a.x, b.x), Math.min(a.y, b.y), Math.abs(a.x - b.x), Math.abs(a.y - b.y))
    }

    /// Where @p point of this item is in the picture as the camera sends it: within 0 to 1 on the picture.
    function _toCamera(point) {
        const shownX = (point.x - root._marginH) / root.videoWidth
        const x = root.pictureMirrored ? 1 - shownX : shownX
        const y = (point.y - root._marginV) / root.videoHeight
        switch (root.pictureRotation) {
        case 90:
            return Qt.point(y, 1 - x)
        case 180:
            return Qt.point(1 - x, 1 - y)
        case 270:
            return Qt.point(1 - y, x)
        default:
            return Qt.point(x, y)
        }
    }

    /// The reverse of _toCamera().
    function _fromCamera(point) {
        let x = point.x
        let y = point.y
        switch (root.pictureRotation) {
        case 90:
            x = 1 - point.y
            y = point.x
            break
        case 180:
            x = 1 - point.x
            y = 1 - point.y
            break
        case 270:
            x = point.y
            y = 1 - point.x
            break
        }
        return Qt.point(root._marginH + (root.pictureMirrored ? 1 - x : x) * root.videoWidth, root._marginV + y * root.videoHeight)
    }

    QGCPalette {
        id: qgcPal
    }

    // The rectangle being dragged.
    Rectangle {
        readonly property rect _selection: root._rectBetween(root._dragStart, root._dragCurrent)

        visible: root._dragging
        color: Qt.rgba(0.1, 0.85, 0.1, 0.25)
        border.color: qgcPal.colorGreen
        border.width: 1
        x: _selection.x
        y: _selection.y
        width: _selection.width
        height: _selection.height
    }

    Rectangle {
        objectName: "cameraTrackingStatus"
        color: "transparent"
        border.color: qgcPal.colorGreen
        border.width: 5
        radius: root._isPoint ? width / 2 : 5
        visible: root._trackingActive
        x: root._trackedRect.x
        y: root._trackedRect.y
        width: root._trackedRect.width
        height: root._trackedRect.height
    }
}
