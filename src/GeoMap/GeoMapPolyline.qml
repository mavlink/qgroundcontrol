import QtQuick
import QtQuick.Shapes

import QGroundControl
import QGroundControl.GeoMap

/// Line through a coordinate list, open; GeoMapPolylineVisuals is the full
/// QGCMapPolylineVisuals counterpart (adds drag and split handles).
/// Lies on the terrain by default, following the ground between the vertices
/// (see GeoMapDrapedArea); set altitudeMode to GeoMapItem.Absolute to render
/// flat at the vertex coordinates' altitude.
Item {
    id: root

    property var scene
    property var surfaceModel
    property var coordinates: []        ///< QGeoCoordinate vertices, open path
    property color strokeColor: QGroundControl.globalPalette.mapMissionTrajectory
    property real strokeWidth: 3
    property real node3DOpacity: 1      ///< Dimming of the draped line, see GeoMapItem.node3DOpacity
    property int altitudeMode: GeoMapItem.ClampToGround

    readonly property bool _hasPath: root.visible && !!root.coordinates && root.coordinates.length > 1

    GeoMapDrapedArea {
        id: drapedLine
        scene: root.scene
        surfaceModel: root.surfaceModel
        closed: false
        coordinates: (root._hasPath && root.altitudeMode === GeoMapItem.ClampToGround) ? root.coordinates : []
        strokeColor: root.strokeColor
        strokeWidth: root.strokeWidth
        node3DOpacity: root.node3DOpacity
    }

    // A line at its own altitude, or one on the ground until its draped line is built: flat between its vertices
    GeoMapProjectedPath {
        id: pathProjector
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: root.altitudeMode
        // Skip the projection work entirely while hidden
        coordinates: (root._hasPath && !drapedLine.draped) ? root.coordinates : []
    }

    Shape {
        visible: pathProjector.projected

        ShapePath {
            strokeColor: root.strokeColor
            strokeWidth: root.strokeWidth
            fillColor: "transparent"
            PathPolyline { path: pathProjector.screenPoints }
        }
    }
}
