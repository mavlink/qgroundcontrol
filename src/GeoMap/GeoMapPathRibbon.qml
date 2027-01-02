import QtQuick
import QtQuick3D
import QtPositioning

import QGroundControl.GeoMap

/// A path through coordinates at their altitudes, drawn in the scene as GeoMapMissionPath is: a ribbon as wide on
/// screen wherever it is, which the terrain hides where it is behind or below it. An invalid coordinate breaks the
/// ribbon (see FlightPathGeometry.setPath). Stays visible in 2D mode, where the altitudes flatten with the terrain.
GeoMapItem {
    id: root

    property var coordinates: []    ///< QGeoCoordinates with their altitude (AMSL, as drawn)
    property real lineWidth: 2
    /// Width left open along the middle, for a path that runs there: at the same depth the two would take turns
    property real innerWidth: 0
    property color lineColor: "white"
    /// Raises the whole path. Applied at the anchor, so a change does not rebuild the path.
    property real altitudeBias: 0
    property bool throughTerrain: false     ///< The terrain does not hide the ribbon

    // The geometry lives inside the 3D delegate (created/destroyed with the scene); this bridges its anchor out
    // for the coordinate binding below
    property var _geometry: null

    readonly property var _camera: scene ? scene.camera : null

    function _reloadPath() {
        if (_geometry) {
            _geometry.setPath(coordinates)
        }
    }

    altitudeMode: GeoMapItem.Absolute
    crossfade3D: false
    coordinate: {
        if (!_geometry || !_geometry.anchorCoordinate.isValid) {
            return QtPositioning.coordinate()
        }
        const anchor = _geometry.anchorCoordinate
        return QtPositioning.coordinate(anchor.latitude, anchor.longitude, anchor.altitude + altitudeBias)
    }

    onCoordinatesChanged: _reloadPath()

    delegate3D: Component {
        // z offsets are relative altitudes; flatten them with the terrain during the 2D<->3D transition (anchor z
        // already tracks terrainScale through GeoMapItem)
        Node {
            scale: Qt.vector3d(1, 1, root.scene ? root.scene.terrainScale : 1)

            Model {
                geometry: FlightPathGeometry {
                    id: pathGeometry

                    scene: root.scene
                }

                materials: CustomMaterial {
                    shadingMode: CustomMaterial.Unshaded
                    cullMode: Material.NoCulling
                    // Opaque unless the path is dimmed: blending would move it to the transparent pass
                    sourceBlend: root.node3DOpacity < 1 ? CustomMaterial.SrcAlpha : CustomMaterial.NoBlend
                    destinationBlend: root.node3DOpacity < 1 ? CustomMaterial.OneMinusSrcAlpha : CustomMaterial.NoBlend
                    vertexShader: "shaders/flightpath.vert"
                    fragmentShader: "shaders/flightpath.frag"

                    property real lineWidth: root.lineWidth
                    property real innerWidth: root.innerWidth
                    // Pixel-to-scene-unit factor at unit distance; the shader scales it by each vertex's own
                    // camera distance
                    property real screenFactor: root._camera ? root._camera.unitsPerPixelAtUnitDistance : 0
                    property color pathColor: root.lineColor
                    // Required by flightpath.frag; this path never highlights
                    property color highlightColor: root.lineColor
                    property color secondHighlightColor: root.lineColor
                    property real highlightPull: 0
                    property real pathOpacity: root.node3DOpacity
                    // Ramps in as the terrain flattens, effectively disabling depth testing in 2D mode (see
                    // flightpath.vert)
                    property real depthPull: root.throughTerrain ? 0.5 : (root.scene ? 0.5 * (1.0 - root.scene.terrainScale) : 0.0)
                }

                Component.onCompleted: {
                    root._geometry = pathGeometry
                    root._reloadPath()
                }
                // A delegate is replaced by a new one before it is destroyed
                Component.onDestruction: {
                    if (root._geometry === pathGeometry) {
                        root._geometry = null
                    }
                }
            }
        }
    }
}
