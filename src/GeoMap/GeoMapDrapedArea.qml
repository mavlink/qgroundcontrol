import QtQuick
import QtQuick3D
import QtPositioning

import QGroundControl.GeoMap

/// A polygon drawn on the terrain itself, so that its area and outline follow the ground and are hidden behind it like
/// the map imagery. Backs GeoMapPolygon; with closed false it draws an open path instead, backing GeoMapPolyline.
GeoMapItem {
    id: root

    property var coordinates: []        ///< QGeoCoordinate vertices, unclosed ring (or path vertices, see closed)
    property bool closed: true          ///< False draws coordinates as an open path: no closing edge, no fill
    property var holes: []              ///< Rings of QGeoCoordinates inside the polygon that its area leaves out
    property color fillColor: "transparent"
    property color strokeColor: "transparent"
    property real strokeWidth: 0        ///< Pixels

    /// The area is built: the polygon is drawn here
    readonly property bool draped: _geometry ? _geometry.outline.length > 0 : false

    // Bridges the geometry's anchor out of the 3D delegate (see GeoMapFenceWall)
    property var _geometry: null

    readonly property var _camera: scene ? scene.camera : null
    // The area is drawn with the terrain's own triangles, which would fight it for the depth buffer. Scaling the area
    // about the camera brings it this fraction closer without moving it on screen; the outline goes as much closer
    // again to stay over the area.
    readonly property real _towardsCamera: 0.003
    // What the terrain's heights are scaled by as it flattens in 2D, which is never quite to nothing (see GeoMap.qml)
    readonly property real _terrainZScale: scene ? Math.max(0.0001, scene.terrainScale * scene.verticalScale) : 1
    readonly property real _strokeOpacity: node3DOpacity * strokeColor.a

    objectName: "geoMapDrapedArea"
    altitudeMode: GeoMapItem.Absolute
    crossfade3D: false      // flattens with the terrain instead
    coordinate: (_geometry && _geometry.anchorCoordinate.isValid) ? _geometry.anchorCoordinate
                                                                   : QtPositioning.coordinate()

    delegate3D: Component {
        Node {
            Node {
                position: root._camera ? root._camera.scenePosition.minus(root.scenePosition).times(root._towardsCamera)
                                       : Qt.vector3d(0, 0, 0)
                scale: Qt.vector3d(1 - root._towardsCamera, 1 - root._towardsCamera, 1 - root._towardsCamera)

                // z offsets are relative altitudes pre-scaled by verticalScale, from an anchor GeoMapItem flattens all
                // the way: scale both as the terrain is, so that the area stays on it through the 2D<->3D transition
                Node {
                    z: (root._geometry && root.scene)
                       ? root._geometry.anchorCoordinate.altitude
                         * (root._terrainZScale - (root.scene.terrainScale * root.scene.verticalScale))
                       : 0
                    scale: Qt.vector3d(1, 1, root.scene ? root._terrainZScale / root.scene.verticalScale : 1)

                    Model {
                        visible: root.fillColor.a > 0

                        geometry: DrapedPolygonGeometry {
                            id: areaGeometry
                            scene: root.scene
                            surfaceModel: root.surfaceModel
                            filled: root.fillColor.a > 0
                            closed: root.closed
                            holes: (root.visible && root.holes) ? root.holes : []
                            // Skip the geometry work entirely while hidden
                            coordinates: (root.visible && root.coordinates) ? root.coordinates : []

                            onOutlineChanged: outlineGeometry.setPath(outline)
                        }

                        materials: PrincipledMaterial {
                            lighting: PrincipledMaterial.NoLighting
                            baseColor: root.fillColor
                            alphaMode: PrincipledMaterial.Blend
                            cullMode: Material.NoCulling
                        }

                        Component.onCompleted: root._geometry = areaGeometry
                        Component.onDestruction: root._geometry = null
                    }

                    // The outline, as wide on screen wherever it is (see GeoMapMissionPath). Its own geometry is
                    // relative to its first point, which is on the terrain as it is now.
                    Node {
                        z: (root._geometry && root.scene)
                           ? (outlineGeometry.anchorCoordinate.altitude - root._geometry.anchorCoordinate.altitude)
                             * root.scene.verticalScale
                           : 0

                        Model {
                            visible: root.strokeColor.a > 0 && root.strokeWidth > 0

                            geometry: FlightPathGeometry {
                                id: outlineGeometry
                                scene: root.scene
                            }

                            materials: CustomMaterial {
                                shadingMode: CustomMaterial.Unshaded
                                cullMode: Material.NoCulling
                                // Opaque unless the polygon is dimmed or its stroke translucent: blending would move it
                                // to the transparent pass
                                sourceBlend: root._strokeOpacity < 1 ? CustomMaterial.SrcAlpha : CustomMaterial.NoBlend
                                destinationBlend: root._strokeOpacity < 1 ? CustomMaterial.OneMinusSrcAlpha
                                                                          : CustomMaterial.NoBlend
                                vertexShader: "shaders/flightpath.vert"
                                fragmentShader: "shaders/flightpath.frag"

                                property real lineWidth: root.strokeWidth
                                property real screenFactor: root._camera ? root._camera.unitsPerPixelAtUnitDistance : 0
                                property color pathColor: root.strokeColor
                                property color highlightColor: root.strokeColor
                                property real pathOpacity: root._strokeOpacity
                                property real depthPull: root._towardsCamera
                            }

                            Component.onCompleted: outlineGeometry.setPath(areaGeometry.outline)
                        }
                    }
                }
            }
        }
    }
}
