/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtQuick.Shapes

import QGroundControl
import QGroundControl.GeoMap

/// Polygon outline/fill from a coordinate list; GeoMapPolygonVisuals is the
/// full QGCMapPolygonVisuals counterpart (adds drag and split handles).
/// Lies on the terrain by default, its outline and fill following the ground
/// between the vertices (see GeoMapDrapedArea); set altitudeMode to
/// GeoMapItem.Absolute to render flat at the vertex coordinates' altitude.
/// Set extrudeHeightMeters to also render a 3D fence wall from the terrain
/// up to that AGL height (visible in 3D mode only; flattens away in 2D).
Item {
    id: root

    property var scene
    property var surfaceModel
    property var coordinates: []        ///< QGeoCoordinate vertices, unclosed ring
    /// Rings of QGeoCoordinates inside the polygon that its area leaves out. Only on the terrain: a polygon at its own
    /// altitude, and the flat shape shown until the draped area is built, are filled across them.
    property var holes: []
    property color strokeColor: QGroundControl.globalPalette.mapMissionTrajectory
    property real strokeWidth: 3
    property color fillColor: "transparent"
    property real extrudeHeightMeters: 0    ///< 0 = flat outline only
    property color extrudeColor: Qt.alpha(strokeColor, 0.25)
    property real node3DOpacity: 1          ///< Dimming of the wall, see GeoMapItem.node3DOpacity
    property int altitudeMode: GeoMapItem.ClampToGround

    readonly property bool _hasRing: root.visible && !!root.coordinates && root.coordinates.length > 2

    GeoMapDrapedArea {
        id: drapedArea
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: (root._hasRing && root.altitudeMode === GeoMapItem.ClampToGround) ? root.coordinates : []
        holes: root.holes
        fillColor: root.fillColor
        strokeColor: root.strokeColor
        strokeWidth: root.strokeWidth
        node3DOpacity: root.node3DOpacity
    }

    // A polygon at its own altitude, or one on the ground until its draped area is built: flat between its vertices
    GeoMapProjectedPath {
        id: pathProjector
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: root.altitudeMode
        // Skip the projection work entirely while hidden; close the ring
        coordinates: (root._hasRing && !drapedArea.draped) ? root.coordinates.concat([root.coordinates[0]]) : []
    }

    Shape {
        visible: pathProjector.projected

        ShapePath {
            strokeColor: root.strokeColor
            // 0 draws a hairline in a Shape: negative is what disables the stroke
            strokeWidth: root.strokeWidth > 0 ? root.strokeWidth : -1
            fillColor: root.fillColor
            PathPolyline { path: pathProjector.screenPoints }
        }
    }

    GeoMapFenceWall {
        visible: root.visible && root.extrudeHeightMeters > 0
        scene: root.scene
        surfaceModel: root.surfaceModel
        heightAglMeters: root.extrudeHeightMeters
        color: root.extrudeColor
        node3DOpacity: root.node3DOpacity
        coordinates: root.coordinates
    }
}
