import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// Loiter circle of a mission item: the circle flown, with its direction arrows and, while interactive, a radius
/// handle. The mission item owns the radius and direction: an edit on the map is reported for the consumer to apply.
GeoMapCircleVisuals {
    id: root

    property var center             ///< QGeoCoordinate, at the altitude the circle is flown at
    property real radius: 0         ///< Meters
    property bool clockwise: true
    /// Meters the radius handle stops at. A loiter needs a radius: the landing patterns allow no less, and a waypoint
    /// keeps its direction as the sign of its radius.
    property real minimumRadius: 1
    /// QGeoCoordinate on the circle that stays put while the radius changes, the center moving away from it. The radius
    /// handle is then across the circle from it. Unset when the center stays put.
    property var fixedPoint: null

    property bool _updatingFromItem: false
    readonly property bool _hasFixedPoint: !!fixedPoint && fixedPoint.isValid && !!center && center.isValid
                                           && fixedPoint.distanceTo(center) > 0

    signal radiusEdited(real radius)
    signal clockwiseEdited(bool clockwise)

    function _radiusForHandlePosition(coordinate) {
        if (!_hasFixedPoint) {
            return Math.max(minimumRadius, center.distanceTo(coordinate))
        }
        // The handle is dragged along the diameter through the fixed point, which is twice the radius away
        const offDiameter = (fixedPoint.azimuthTo(coordinate) - fixedPoint.azimuthTo(center)) * Math.PI / 180
        return Math.max(minimumRadius, fixedPoint.distanceTo(coordinate) * Math.cos(offDiameter) / 2)
    }

    function _updateFromItem() {
        _updatingFromItem = true
        circle.clockwiseRotation = clockwise
        circle.radius.rawValue = radius
        _updatingFromItem = false
    }

    mapCircle: circle
    interactive: false
    altitudeMode: GeoMapItem.Absolute
    centerDragHandleVisible: false
    radiusHandleAzimuth: _hasFixedPoint ? fixedPoint.azimuthTo(center) : 90
    radiusForHandlePosition: _radiusForHandlePosition
    onRadiusChanged: _updateFromItem()
    onClockwiseChanged: _updateFromItem()

    QGCMapCircle {
        id: circle
        center: root.center
        showRotation: true

        onClockwiseRotationChanged: {
            if (!root._updatingFromItem) {
                root.clockwiseEdited(circle.clockwiseRotation)
            }
        }
    }

    Connections {
        target: circle.radius

        function onRawValueChanged() {
            if (!root._updatingFromItem) {
                root.radiusEdited(circle.radius.rawValue)
            }
        }
    }

    Component.onCompleted: _updateFromItem()
}
