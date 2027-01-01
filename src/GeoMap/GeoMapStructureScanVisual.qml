pragma ComponentBehavior: Bound

import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.GeoMap

import "GeoMapAltitude.js" as GeoMapAltitude

/// Map visuals of a Structure Scan: the structure polygon, editable with the polygon tools while the
/// item is being edited, the path flown around it and the entry/exit marker. The structure polygon is draped over
/// the terrain. The path is at the altitudes flown: the flight polygon once for each layer, and the way up or down
/// from the entrance altitude to the layers and back, which is where the mission path arrives and leaves. It is
/// drawn in the scene like the mission path, so the terrain hides what is behind it. Seen from above the layers are
/// one outline. While the item is current, arrows show which way around the
/// first and the last layer are flown, as GeoMapTransectStyleVisuals does for its transects; the terrain hides them
/// with the path they are on.
Item {
    id: root

    property var item           ///< VisualMissionItem (StructureScanComplexItem)
    property var scene
    property var surfaceModel
    // Null until GeoMapMissionItems wires it: undefined would reset the target of the Connections on it to their parent
    property var mapView: null  ///< GeoMapView hosting the polygon tools, see GeoMapPolygonVisuals
    // DEM-vs-home-AMSL bias, wired by GeoMapMissionItems (see GeoMapWaypointItem)
    property real homeTerrainBias: 0
    property real node3DOpacity: 1     ///< Dimming of the marker's 3D node, see GeoMapItem.node3DOpacity
    property bool pickable: true       ///< The marker takes clicks; false lets them through to the map
    property bool draggable: false     ///< The item is being edited: its structure polygon can be reshaped

    readonly property color _areaColor: Qt.alpha(QGroundControl.globalPalette.surveyPolygonInterior, 0.5)
    readonly property bool _currentItem: item.isCurrentItem
    // The flight polygon is only rebuilt when a drag of the structure polygon ends
    readonly property bool _dragging: item.structurePolygon.vertexDrag

    // terrainDataHeightAt does not notify: bumped as terrain data arrives while the entrance altitude is unknown
    property int _terrainRev: 0

    /// The entry coordinate at the altitude the structure is entered at; at the entrance height above the terrain
    /// data, which is what the vehicle flies over, while home has no altitude yet (see GeoMapAltitude.displayAmsl)
    readonly property var _entryCoordinate: {
        root._terrainRev
        const coordinate = root.item.coordinate
        if (!coordinate.isValid) {
            return coordinate
        }
        const amsl = root.item.amslEntryAlt
        const terrainHeight = isNaN(amsl) && root.surfaceModel ? root.surfaceModel.terrainDataHeightAt(coordinate) : NaN
        const altitude = GeoMapAltitude.displayAmsl(amsl, root.item.entranceAlt.rawValue, terrainHeight,
                                                    root.homeTerrainBias)
        return QtPositioning.coordinate(coordinate.latitude, coordinate.longitude, altitude + root.homeTerrainBias)
    }

    /// Altitude above home of each layer, in the order flown, as StructureScanComplexItem::appendMissionItems
    readonly property var _layerAltitudes: {
        // A scan without a path draws no layer, however many its height makes
        if (!root._hasFlightPath) {
            return []
        }
        const layerHeight = root.item.cameraCalc.adjustedFootprintFrontal.rawValue
        const fromTop = root.item.startFromTop.rawValue
        const first = fromTop ? root.item.structureHeight.rawValue - layerHeight / 2
                              : root.item.scanBottomAlt.rawValue + layerHeight / 2
        const altitudes = []
        for (let layer = 0; layer < root.item.layers.rawValue; layer++) {
            altitudes.push(first + (fromTop ? -layer : layer) * layerHeight)
        }
        return altitudes
    }

    /// Home's altitude as drawn, which the altitudes above home are added to: with the home terrain bias, and the
    /// stand-in of _entryCoordinate while home has no altitude
    readonly property real _homeAltitude: _entryCoordinate.altitude - item.entranceAlt.rawValue
    readonly property var _ring: item.flightPolygon.path
    readonly property bool _hasFlightPath: !_dragging && _ring.length > 2 && _entryCoordinate.isValid
    /// The vertex of the flight polygon every layer starts and ends at; the layers are flown towards the next one
    readonly property int _entryVertex: Math.max(0, _ring.findIndex(
        vertex => vertex.latitude === _entryCoordinate.latitude && vertex.longitude === _entryCoordinate.longitude))

    /// Seen from above every layer is the same outline: only one is drawn while the scan is dimmed, as the layers
    /// blended on each other would not look dimmed
    readonly property bool _oneOutline: !!scene && scene.terrainScale === 0 && node3DOpacity < 1

    /// The lines flown, an invalid coordinate ending each: the flight polygon at each layer, then the vertical run
    /// at the entry point that joins the entrance altitude and the layers
    readonly property var _flightLines: {
        if (!root._hasFlightPath) {
            return []
        }
        const ring = root._ring
        const entry = root._entryCoordinate
        const entranceAlt = root.item.entranceAlt.rawValue
        const homeAltitude = root._homeAltitude
        const lines = []
        let lowest = entranceAlt
        let highest = entranceAlt
        for (const altitude of root._oneOutline ? root._layerAltitudes.slice(0, 1) : root._layerAltitudes) {
            lowest = Math.min(lowest, altitude)
            highest = Math.max(highest, altitude)
            for (const vertex of ring.concat([ring[0]])) {
                lines.push(QtPositioning.coordinate(vertex.latitude, vertex.longitude, homeAltitude + altitude))
            }
            lines.push(QtPositioning.coordinate())
        }
        if (!root._oneOutline) {
            lines.push(QtPositioning.coordinate(entry.latitude, entry.longitude, homeAltitude + lowest),
                       QtPositioning.coordinate(entry.latitude, entry.longitude, homeAltitude + highest))
        }
        return lines
    }

    property bool areaShowsTerrainCollision: true  ///< See GeoMapMissionItems.areaShowsTerrainCollision

    signal clicked()

    /// Vertex of the flight polygon, offset vertices on from the entry one, on the layer flown at altitude above home
    function _layerVertex(offset, altitude) {
        const vertex = root._ring[(root._entryVertex + offset + root._ring.length) % root._ring.length]
        return QtPositioning.coordinate(vertex.latitude, vertex.longitude, root._homeAltitude + altitude)
    }

    function _terrainDataArrived() {
        root._terrainRev++
    }

    objectName: "geoMapStructureScanVisual"

    Connections {
        target: root.surfaceModel
        enabled: isNaN(root.item.amslEntryAlt)

        // Terrain tiles arrive in bursts
        function onTerrainDataChanged() {
            Qt.callLater(root._terrainDataArrived)
        }
    }

    GeoMapPolygonVisuals {
        scene: root.scene
        surfaceModel: root.surfaceModel
        mapPolygon: root.item.structurePolygon
        mapView: root.mapView
        interactive: root.draggable
        borderColor: "black"
        borderWidth: 1
        fillColor: root._areaColor
        altColor: root.areaShowsTerrainCollision ? Qt.alpha(QGroundControl.globalPalette.surveyPolygonTerrainCollision, 0.5) : root._areaColor
        // The polygon is drawn on the terrain, which does not follow this item's opacity
        node3DOpacity: root.node3DOpacity
    }

    GeoMapPathRibbon {
        objectName: "geoMapStructureScanFlightPath"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._flightLines
        node3DOpacity: root.node3DOpacity
    }

    // Direction of the leg the first layer is entered on and of the one the last layer is left on
    Repeater {
        model: [
            { layer: 0, from: 0, to: 1, fraction: 0.25 },
            { layer: root._layerAltitudes.length - 1, from: -1, to: 0, fraction: 0.75 }
        ]

        GeoMapSegmentArrow {
            required property var modelData
            readonly property bool _shown: root._currentItem && root._hasFlightPath && root._layerAltitudes.length > 0

            objectName: "geoMapStructureScanArrow"
            scene: root.scene
            surfaceModel: root.surfaceModel
            visible: _shown
            fromCoord: _shown ? root._layerVertex(modelData.from, root._layerAltitudes[modelData.layer])
                              : QtPositioning.coordinate()
            toCoord: _shown ? root._layerVertex(modelData.to, root._layerAltitudes[modelData.layer])
                            : QtPositioning.coordinate()
            fraction: modelData.fraction
            // As the path they are on
            hideBehindTerrain: true
        }
    }

    // The scan is entered and left at the same point: one marker, where the mission path arrives and leaves
    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: root._entryCoordinate
        index: root.item.sequenceNumber
        label: qsTr("Entry/Exit")
        checked: root._currentItem
        node3DOpacity: root.node3DOpacity
        visible: root.item.exitCoordinate.isValid && !root._dragging
        pickable: root.pickable

        onClicked: root.clicked()
    }
}
