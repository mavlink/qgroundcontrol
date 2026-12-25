pragma ComponentBehavior: Bound

import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.GeoMap

/// \brief GeoMap visuals for PerimeterScanComplexItem.
///
/// Shows the perimeter polygon with the standard GeoMapPolygonVisuals component, which provides the Polygon Tools
/// toolbar (Basic, Circular, Trace, Load KML, …) while the item is being edited. The polygon is draped over the
/// terrain. While the item is selected the path flown around the perimeter is drawn at the scan altitude, and a
/// marker shows where the scan is entered.
Item {
    id: root

    property var item           ///< VisualMissionItem (PerimeterScanComplexItem)
    property var scene
    property var surfaceModel
    // Null until GeoMapMissionItems wires it: undefined would reset the target of the Connections on it to their parent
    property var mapView: null  ///< GeoMapView hosting the polygon tools
    property real homeTerrainBias: 0   ///< Offset between the drawn terrain and AMSL, wired by GeoMapMissionItems
    property real node3DOpacity: 1     ///< Dimming of the 3D content, which does not follow this item's opacity
    property bool pickable: true       ///< The marker takes clicks; false lets them through to the map
    property bool draggable: false     ///< The item is being edited: its polygon can be reshaped

    readonly property color _color: "#00cc44"
    readonly property bool _currentItem: item.isCurrentItem
    readonly property var _polygon: item.perimeterPolygon

    // terrainDataHeightAt does not notify: bumped as terrain data arrives while home has no altitude
    property int _terrainRev: 0

    /// Altitude the scan is drawn at. Home has no altitude until its terrain query answers: until then the scan
    /// stands at its height above the terrain data under its entry point.
    readonly property real _drawnAltitude: {
        root._terrainRev
        const amsl = root.item.amslEntryAlt
        if (!isNaN(amsl)) {
            return amsl + root.homeTerrainBias
        }
        const coordinate = root.item.coordinate
        const terrainHeight = (root.surfaceModel && coordinate.isValid)
                              ? root.surfaceModel.terrainDataHeightAt(coordinate) : NaN
        return (isNaN(terrainHeight) ? 0 : terrainHeight) + root.item.altitude.rawValue
    }

    /// The perimeter in the order flown, closed back onto its first vertex
    readonly property var _flightPath: {
        const vertices = root._polygon.path
        if (!root._currentItem || vertices.length < 2) {
            return []
        }
        return vertices.concat([vertices[0]]).map(
            vertex => QtPositioning.coordinate(vertex.latitude, vertex.longitude, root._drawnAltitude))
    }

    signal clicked()

    function _terrainDataArrived() {
        root._terrainRev++
    }

    objectName: "geoMapPerimeterScanVisual"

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
        mapPolygon: root._polygon
        mapView: root.mapView
        interactive: root.draggable
        borderWidth: 2
        borderColor: root._color
        fillColor: Qt.alpha(root._color, 0.08)
        node3DOpacity: root.node3DOpacity
    }

    GeoMapPathRibbon {
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._flightPath
        lineColor: root._color
        node3DOpacity: root.node3DOpacity
    }

    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: QtPositioning.coordinate(root.item.coordinate.latitude, root.item.coordinate.longitude,
                                             root._drawnAltitude)
        index: root.item.sequenceNumber
        checked: root._currentItem
        node3DOpacity: root.node3DOpacity
        visible: root._polygon.isValid
        pickable: root.pickable

        onClicked: root.clicked()
    }
}
