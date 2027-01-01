pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import QtPositioning

import QGroundControl
import QGroundControl.GeoMap

import "GeoMapAltitude.js" as GeoMapAltitude

/// Map visuals of a transect style item, used by Survey and as the base of GeoMapCorridorScanVisual: the
/// survey area polygon, editable while the item is being edited, the transects (all of them for the current item,
/// otherwise only the entry and exit ones of a survey with turnarounds), their direction arrows and the entry and
/// exit markers. The area is draped over the terrain; the transects and markers are at the flight altitude.
Item {
    id: root

    property var item           ///< VisualMissionItem (TransectStyleComplexItem)
    property var scene
    property var surfaceModel
    // Null until GeoMapMissionItems wires it: undefined would reset the target of the Connections on it to their parent
    property var mapView: null  ///< GeoMapView hosting the polygon tools, see GeoMapPolygonVisuals
    // DEM-vs-home-AMSL bias, wired by GeoMapMissionItems (see GeoMapWaypointItem)
    property real homeTerrainBias: 0
    property real node3DOpacity: 1     ///< Dimming of the markers' 3D nodes, see GeoMapItem.node3DOpacity
    property bool pickable: true       ///< The markers take clicks; false lets them through to the map
    property bool draggable: false     ///< The item is being edited: its survey area can be reshaped
    property bool polygonInteractive: true  ///< False keeps the area display-only, for an item edited by other means
    property bool hideMapPolygon: false     ///< Hides the area, the transects and the markers while they are stale
    property real polygonBorderWidth: 1
    property bool areaShowsTerrainCollision: true  ///< See GeoMapMissionItems.areaShowsTerrainCollision
    /// The outer ring of the area, then its holes, each a list of coordinates: drawn as the area instead of the
    /// polygon, for an area whose polygon joins its holes to the outer ring with bridges. Empty draws the polygon.
    property var areaRings: []

    signal clicked()

    readonly property var _mapPolygon: item.surveyAreaPolygon
    readonly property color _areaColor: Qt.alpha(QGroundControl.globalPalette.surveyPolygonInterior, 0.5)
    readonly property color _areaAltColor: areaShowsTerrainCollision ? Qt.alpha(QGroundControl.globalPalette.surveyPolygonTerrainCollision, 0.5) : _areaColor
    readonly property bool _currentItem: item.isCurrentItem
    // The transects are only rebuilt when a drag ends
    readonly property bool _vertexDrag: _mapPolygon.vertexDrag || hideMapPolygon
    readonly property var _transectPoints: item.visualTransectPoints
    readonly property var _entryIndices: item.visualTransectEntryIndices
    readonly property var _exitIndices: item.visualTransectExitIndices
    // Items loaded from a plan file have no transect structure until rebuilt, so fall back to a fixed point stride
    readonly property bool _hasTransectIndices: _entryIndices.length > 0 && _entryIndices.length === _exitIndices.length
    readonly property bool _hasTurnaround: item.turnAroundDistance.rawValue !== 0
    readonly property int _transectStride: _hasTurnaround ? 4 : 2
    readonly property int _transectCount: _hasTransectIndices ? _entryIndices.length : _transectPoints.length / _transectStride
    readonly property int _firstTrueTransectIndex: _hasTransectIndices ? _entryIndices[0] : (_hasTurnaround ? 1 : 0)
    readonly property int _secondTrueTransectIndex: _hasTransectIndices ? _entryIndices[Math.min(1, _entryIndices.length - 1)]
                                                                        : _firstTrueTransectIndex + _transectStride
    readonly property int _lastTrueTransectIndex: _hasTransectIndices ? _exitIndices[_exitIndices.length - 1]
                                                                      : _transectPoints.length - (_hasTurnaround ? 2 : 1)
    readonly property int _previousTrueTransectIndex: _hasTransectIndices ? _exitIndices[Math.max(0, _exitIndices.length - 2)]
                                                                          : _lastTrueTransectIndex - _transectStride
    readonly property bool _showAllTransects: _currentItem && !_vertexDrag
    readonly property bool _showEntryExitTransects: !_currentItem && !_vertexDrag && _hasTurnaround && _transectPoints.length >= 2

    // A survey that follows the terrain is flown at its distance to the surface, all along its transects: the plan
    // only has their ends. The others are flown level, at an altitude that is unknown until it can be worked out (a
    // relative altitude needs home).
    readonly property bool _followsTerrain: item.cameraCalc.distanceMode === QGroundControl.AltitudeFrameCalcAboveTerrain
                                            || item.cameraCalc.distanceMode === QGroundControl.AltitudeFrameTerrain
    readonly property real _transectAltAMSL: _followsTerrain ? NaN : item.amslEntryAlt
    // In the terrain frame the entry and the exit are drawn over the terrain data too, where the transects are
    readonly property bool _terrainFrame: item.cameraCalc.distanceMode === QGroundControl.AltitudeFrameTerrain

    // Meters between the points a terrain following transect is drawn through, the terrain data being about as fine.
    // Wider on a survey long enough to be drawn through more than _maxTerrainSamples points.
    readonly property real _terrainSampleSpacing: 30
    readonly property int _maxTerrainSamples: 2000
    readonly property real _transectSpacing: _followsTerrain ? Math.max(_terrainSampleSpacing,
                                                                        item.complexDistance / _maxTerrainSamples)
                                                             : 0

    // terrainDataHeightAt does not notify: bumped as terrain data arrives while an altitude is taken from the terrain
    property int _terrainRev: 0

    /// The lines drawn: all the transects as one, or the entry and the exit one
    readonly property var _transectLines: {
        if (_showAllTransects) {
            return [_flightLine(_transectPoints)]
        }
        if (_showEntryExitTransects) {
            return [_flightLine(_transectPoints.slice(0, 2)), _flightLine(_transectPoints.slice(-2))]
        }
        return []
    }

    /// coordinate at the altitude it is flown at; amsl is NaN while that is only known as a height above the terrain.
    /// The terrain is the data the vehicle flies over, not the surface drawn from it, which changes with the view.
    function _flightCoordinate(coordinate, amsl) {
        root._terrainRev
        if (!coordinate.isValid) {
            return coordinate
        }
        const terrainHeight = isNaN(amsl) && root.surfaceModel ? root.surfaceModel.terrainDataHeightAt(coordinate) : NaN
        const altitude = GeoMapAltitude.displayAmsl(amsl, root.item.cameraCalc.distanceToSurface.rawValue, terrainHeight,
                                                    root.homeTerrainBias)
        return QtPositioning.coordinate(coordinate.latitude, coordinate.longitude, altitude + root.homeTerrainBias)
    }

    /// The line through points as it is flown: over the terrain between them when the survey follows it
    function _flightLine(points) {
        const path = GeoMapAltitude.subdividedPath(
                       points, root._transectSpacing, (from, to) => from.distanceTo(to),
                       (from, to, fraction) => from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to)))
        return path.map(point => root._flightCoordinate(point, root._transectAltAMSL))
    }

    /// Where the direction arrow of the transect from the point at index is, fraction of the way along it: on the
    /// leg of the line drawn there, which is the transect itself unless it follows the terrain. Invalid coordinates,
    /// which hide the arrow, when there is no such transect.
    function _arrowLeg(index, fraction) {
        const from = root._transectPoints[index]
        const to = root._transectPoints[index + 1]
        if (!root._showAllTransects || !from || !to) {
            return { from: QtPositioning.coordinate(), to: QtPositioning.coordinate(), fraction: 0 }
        }
        const line = root._flightLine([from, to])
        const leg = GeoMapAltitude.legAtFraction(line.length, fraction)
        return { from: line[leg.index], to: line[leg.index + 1], fraction: leg.fraction }
    }

    function _terrainDataArrived() {
        root._terrainRev++
    }

    objectName: "geoMapTransectStyleVisuals"

    Connections {
        target: root.surfaceModel
        enabled: isNaN(root._transectAltAMSL) || isNaN(root.item.amslEntryAlt) || isNaN(root.item.amslExitAlt)

        // Terrain tiles arrive in bursts
        function onTerrainDataChanged() {
            Qt.callLater(root._terrainDataArrived)
        }
    }

    GeoMapPolygonVisuals {
        scene: root.scene
        surfaceModel: root.surfaceModel
        mapPolygon: root._mapPolygon
        mapView: root.mapView
        interactive: root.draggable && root.polygonInteractive
        visible: !root.hideMapPolygon && root.areaRings.length === 0
        borderColor: "black"
        borderWidth: root.polygonBorderWidth
        fillColor: root._areaColor
        altColor: root._areaAltColor
        // The area is drawn on the terrain, which does not follow this item's opacity
        node3DOpacity: root.node3DOpacity
    }

    GeoMapPolygon {
        objectName: "geoMapTransectAreaRings"
        scene: root.scene
        surfaceModel: root.surfaceModel
        visible: !root.hideMapPolygon && root.areaRings.length > 0
        coordinates: root.areaRings.length > 0 ? root.areaRings[0] : []
        holes: root.areaRings.slice(1)
        strokeWidth: 0
        fillColor: root._mapPolygon.showAltColor ? root._areaAltColor : root._areaColor
        node3DOpacity: root.node3DOpacity
    }

    GeoMapProjectedPath {
        id: transectProjector
        objectName: "geoMapTransects"
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        // An invalid coordinate ends a line
        coordinates: root._transectLines.reduce(
                         (path, line) => path.concat(path.length > 0 ? [QtPositioning.coordinate()] : [], line), [])
    }

    // Only what is in front of the camera: a view from among the transects has some of them behind it
    Shape {
        visible: transectProjector.screenLines.length > 0

        ShapePath {
            strokeColor: "white"
            strokeWidth: 2
            fillColor: "transparent"

            PathMultiline {
                paths: transectProjector.screenLines
            }
        }
    }

    // Direction of the first two and the last two transects
    Repeater {
        model: [
            { from: root._firstTrueTransectIndex, fraction: 0.25, shown: true },
            { from: root._secondTrueTransectIndex, fraction: 0.25, shown: root._transectCount > 3 },
            { from: root._previousTrueTransectIndex - 1, fraction: 0.75, shown: root._transectCount > 3 },
            { from: root._lastTrueTransectIndex - 1, fraction: 0.75, shown: true }
        ]

        GeoMapSegmentArrow {
            required property var modelData
            readonly property var _leg: root._arrowLeg(modelData.from, modelData.fraction)

            objectName: "geoMapTransectArrow"
            scene: root.scene
            surfaceModel: root.surfaceModel
            visible: root._showAllTransects && modelData.shown
            fromCoord: _leg.from
            toCoord: _leg.to
            fraction: _leg.fraction
        }
    }

    // Entry point
    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: root._flightCoordinate(root.item.coordinate, root._terrainFrame ? NaN : root.item.amslEntryAlt)
        index: root.item.sequenceNumber
        checked: root._currentItem
        node3DOpacity: root.node3DOpacity
        visible: root.item.exitCoordinate.isValid && !root._vertexDrag
        pickable: root.pickable

        onClicked: root.clicked()
    }

    // Exit point
    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: root._flightCoordinate(root.item.exitCoordinate, root._terrainFrame ? NaN : root.item.amslExitAlt)
        index: root.item.lastSequenceNumber
        checked: root._currentItem
        node3DOpacity: root.node3DOpacity
        visible: root.item.exitCoordinate.isValid && !root._vertexDrag
        pickable: root.pickable

        onClicked: root.clicked()
    }
}
