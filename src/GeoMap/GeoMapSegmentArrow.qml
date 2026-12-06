/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtPositioning

import QGroundControl.GeoMap

/// Direction-indicator chevron positioned along a single fromCoord->toCoord
/// segment, at fraction of the way between them (screen-space, see
/// GeoMapMissionArrow). Self-contained (owns its own GeoMapProjectedPath)
/// for one-off segments.
Item {
    id: root

    property var scene
    property var surfaceModel
    property var fromCoord: QtPositioning.coordinate()
    property var toCoord: QtPositioning.coordinate()
    property real fraction: 0.75   ///< 0..1 along fromCoord -> toCoord
    /// Hides the chevron where the terrain is in front of it, for a segment drawn in the scene, which the terrain
    /// hides too
    property bool hideBehindTerrain: false

    // surfaceHidesPoint does not notify: bumped as the terrain drawn changes
    property int _terrainRev: 0

    /// The point of the segment the chevron is at: fraction of the way along it in mercator, which the segment is
    /// drawn straight in. Its projection is on the segment on screen, but in a tilted view not fraction of the way
    /// between the projected ends.
    readonly property var _anchor: {
        const from = root.fromCoord
        const to = root.toCoord
        if (!from.isValid || !to.isValid) {
            return QtPositioning.coordinate()
        }
        const mercatorY = (latitude) => Math.log(Math.tan(Math.PI / 4 + latitude * Math.PI / 360))
        const y = mercatorY(from.latitude) + (mercatorY(to.latitude) - mercatorY(from.latitude)) * root.fraction
        return QtPositioning.coordinate((2 * Math.atan(Math.exp(y)) - Math.PI / 2) * 180 / Math.PI,
                                        from.longitude + (to.longitude - from.longitude) * root.fraction,
                                        from.altitude + (to.altitude - from.altitude) * root.fraction)
    }

    function _terrainChanged() {
        root._terrainRev++
    }

    GeoMapProjectedPath {
        id: segmentPath
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinates: [root.fromCoord, root.toCoord, root._anchor]
    }

    readonly property bool _ready: segmentPath.projected && segmentPath.screenPoints.length > 2
    readonly property bool _onScreen: {
        if (!root._ready) {
            return false
        }
        const point = segmentPath.screenPoints[2]
        const viewport = root.scene.camera.viewportSize
        // The chevron turns around its screen point
        const margin = chevron.width
        return point.x >= -margin && point.x <= viewport.width + margin
               && point.y >= -margin && point.y <= viewport.height + margin
    }
    // Reads the screen points to be evaluated again when the camera moves. A chevron off screen is not checked: the
    // terrain would be sampled on every camera move for nothing that shows.
    readonly property bool _hidden: {
        root._terrainRev
        segmentPath.screenPoints
        if (!root.hideBehindTerrain || !root._onScreen || !root.surfaceModel) {
            return false
        }
        return root.surfaceModel.surfaceHidesPoint(root.scene.camera, root._anchor,
                                                   root.scene.verticalScale * root.scene.terrainScale)
    }

    GeoMapMissionArrow {
        id: chevron
        objectName: "geoMapSegmentArrowChevron"
        visible: root._ready && !root._hidden
        screenPoint: root._ready ? segmentPath.screenPoints[2] : Qt.point(0, 0)
        heading: root._ready
            ? Math.atan2(segmentPath.screenPoints[1].x - segmentPath.screenPoints[0].x,
                         -(segmentPath.screenPoints[1].y - segmentPath.screenPoints[0].y)) * 180 / Math.PI
            : 0
    }

    Connections {
        target: root.hideBehindTerrain && root.surfaceModel ? root.surfaceModel : null

        // Terrain patches arrive in bursts
        function onTerrainHeightsChanged() {
            Qt.callLater(root._terrainChanged)
        }
    }
}
