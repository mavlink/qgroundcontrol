import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// "+" button halfway along MissionController.splitSegment, the leg arriving at the current item, for inserting a
/// waypoint there (the GeoMap counterpart of the split indicator of the QtLocation Plan map). It sits on the mission
/// path, so it follows the leg's altitude in 3D, and is hidden while the leg is too short on screen to hold it between
/// the markers of its two ends.
GeoMapItem {
    id: root

    property var missionController
    property real homeTerrainBias: 0   ///< See GeoMapWaypointItem.homeTerrainBias
    /// The button shows on legs longer than this on screen, such as twice the distance markers are grouped at
    property real minimumLegLength: 0

    readonly property var _segment: missionController ? missionController.splitSegment : null

    // midpoint() and terrainHeightAt() do not notify: bumped when the leg or the terrain under it changes
    property int _legRev: 0
    property int _terrainRev: 0

    readonly property var _midpoint: {
        root._legRev
        return root._segment ? root._segment.midpoint() : QtPositioning.coordinate()
    }

    // Terrain-frame legs are draped over the DEM (see GeoMapMissionPath): the height above terrain ramps between the
    // leg's ends, with a spline's own vertical shape on top. The ramp and the shape are taken halfway between the ends:
    // exact on a straight leg, approximate on a spline, whose midpoint by distance is not halfway through the curve.
    readonly property bool _terrainLeg: !!surfaceModel && !!_segment
                                        && _segment.segmentType === FlightPathSegment.SegmentTypeTerrainFrame
    readonly property real _amsl: {
        root._legRev
        root._terrainRev
        if (!root._midpoint.isValid || !root._terrainLeg) {
            return root._midpoint.altitude
        }
        const startAltitude = root._segment.coord1AMSLAlt
        const endAltitude = root._segment.coord2AMSLAlt
        const startAgl = startAltitude - root.surfaceModel.terrainHeightAt(root._segment.coordinate1)
        const endAgl = endAltitude - root.surfaceModel.terrainHeightAt(root._segment.coordinate2)
        const splineShape = root._midpoint.altitude - ((startAltitude + endAltitude) / 2)
        return root.surfaceModel.terrainHeightAt(root._midpoint) + ((startAgl + endAgl) / 2) + splineShape
    }

    // The spline samples, or the two ends of a straight leg, with their AMSL altitudes
    readonly property var _legPath: {
        if (!root._segment) {
            return []
        }
        if (root._segment.splinePath.length > 1) {
            return root._segment.splinePath
        }
        const start = root._segment.coordinate1
        const end = root._segment.coordinate2
        return [QtPositioning.coordinate(start.latitude, start.longitude, root._segment.coord1AMSLAlt),
                QtPositioning.coordinate(end.latitude, end.longitude, root._segment.coord2AMSLAlt)]
    }
    readonly property bool _legAltitudesKnown: _legPath.every(point => !isNaN(point.altitude))

    readonly property real _screenLegLength: {
        if (!legPath.projected) {
            return 0
        }
        const points = legPath.screenPoints
        let length = 0
        for (let i = 1; i < points.length; i++) {
            length += Math.hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y)
        }
        return length
    }

    /// The button was clicked; coordinate is the horizontal position to insert a waypoint at
    signal clicked(var coordinate)

    objectName: "geoMapMissionSplitIndicator"
    width: splitIndicator.width
    height: splitIndicator.height
    anchorPoint: Qt.point(width / 2, height / 2)
    // An altitude is unknown while an end of the leg waits on its terrain query: the button stays usable on the ground
    altitudeMode: isNaN(_amsl) ? GeoMapItem.ClampToGround : GeoMapItem.Absolute
    coordinate: QtPositioning.coordinate(_midpoint.latitude, _midpoint.longitude,
                                         isNaN(_amsl) ? 0 : _amsl + homeTerrainBias)
    visible: _midpoint.isValid && _screenLegLength > minimumLegLength

    // The leg at the altitudes of its ends or spline samples, so that a tilted view measures the leg on screen and
    // not its track on the ground. A terrain-frame leg is drawn draped between its ends, which this does not follow.
    // It lies on the ground while an altitude is unknown, as the button does. A curve can be far longer on screen
    // than its chord.
    GeoMapProjectedPath {
        id: legPath
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: root._legAltitudesKnown ? GeoMapItem.Absolute : GeoMapItem.ClampToGround
        coordinates: root._legAltitudesKnown
                     ? root._legPath.map(point => QtPositioning.coordinate(point.latitude, point.longitude,
                                                                           point.altitude + root.homeTerrainBias))
                     : root._legPath
    }

    SplitIndicator {
        id: splitIndicator
        onClicked: root.clicked(QtPositioning.coordinate(root._midpoint.latitude, root._midpoint.longitude))
    }

    Connections {
        target: root._segment

        function onCoordinate1Changed() { root._legRev++ }
        function onCoordinate2Changed() { root._legRev++ }
        function onCoord1AMSLAltChanged() { root._legRev++ }
        function onCoord2AMSLAltChanged() { root._legRev++ }
        function onSplinePathChanged() { root._legRev++ }
    }

    Connections {
        target: root.surfaceModel
        enabled: root._terrainLeg

        function onTerrainHeightsChanged() { root._terrainRev++ }
    }
}
