import QtQuick
import QtQuick3D

import QGroundControl.GeoMap

/// Buildings standing on the terrain. They flatten with it on the way to 2D, where there are none.
Repeater {
    id: root

    property var scene
    property var surfaceModel
    property var tiles: []      ///< BuildingTile list

    // Not part of the model binding, which would then replace the model on every frame of the 2D<->3D transition
    readonly property bool _shown: scene ? scene.terrainScale > 0 : false

    model: _shown ? tiles : []

    delegate: GeoMapItem {
        id: tileItem

        required property var modelData

        objectName: "geoMapBuildingTile"
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        crossfade3D: false      // flattens with the terrain instead
        coordinate: modelData.anchor

        delegate3D: Component {
            Node {
                // The terrain's own scale, see GeoMap.qml
                scale: Qt.vector3d(1, 1, tileItem.scene ? Math.max(0.0001, tileItem.scene.terrainScale * tileItem.scene.verticalScale) : 1)

                Model {
                    geometry: BuildingGeometry {
                        surfaceModel: tileItem.surfaceModel
                        tile: tileItem.modelData
                    }

                    materials: PrincipledMaterial {
                        baseColor: "#c8c4bc"
                        roughness: 1
                    }
                }
            }
        }
    }
}
