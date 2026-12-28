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

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// Fly-view 2D/3D map.
/// Fly-view specific map content (vehicle items, trajectory, ...) lands here.
GeoMapView {
    id: root

    property bool compact: false
    readonly property alias rtkFitCoordinates: baseStation.fitCoordinates

    allowGCSLocationCenter: true
    allowVehicleLocationCenter: true
    keepVehicleCentered: QGroundControl.settingsManager.flyViewSettings.keepMapCenteredOnVehicle.rawValue

    // Guided-action indicators for the map click drop panel (FlyViewMapClickDropPanel)
    readonly property var gotoIndicator: gotoMarker.indicator
    readonly property var orbitIndicator: orbitVisuals.indicator

    readonly property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _missionController: globals.planMasterControllerFlyView ? globals.planMasterControllerFlyView.missionController : null
    readonly property var _rallyPointController: globals.planMasterControllerFlyView ? globals.planMasterControllerFlyView.rallyPointController : null
    readonly property var _geoFenceController: globals.planMasterControllerFlyView ? globals.planMasterControllerFlyView.geoFenceController : null

    // DEM height minus vehicle-reported AMSL, sampled at home for the active
    // vehicle. Computed once here and shared by GeoMapMissionPath and every
    // GeoMapMissionItems marker instead of each re-sampling the same DEM
    // lookup independently (see GeoMapVehicleItem for the same correction
    // applied per-vehicle in the marker Repeater below, where it can't be
    // shared since each vehicle has its own home position).
    property real _activeVehicleHomeTerrainBias: 0

    function _updateActiveVehicleHomeTerrainBias() {
        if (root.surfaceModel && root._activeVehicle && root._activeVehicle.homePosition.isValid && !isNaN(root._activeVehicle.homePosition.altitude)) {
            root._activeVehicleHomeTerrainBias = root.surfaceModel.terrainDataHeightAt(root._activeVehicle.homePosition) - root._activeVehicle.homePosition.altitude
        } else {
            root._activeVehicleHomeTerrainBias = 0
        }
    }

    on_ActiveVehicleChanged: _updateActiveVehicleHomeTerrainBias()
    onSurfaceModelChanged: _updateActiveVehicleHomeTerrainBias()

    // Guided commands hold the vehicle's current altitude; same bias-corrected
    // AMSL as GeoMapVehicleItem so indicators line up with the rendered vehicle.
    // NaN while the vehicle reports none.
    readonly property real _activeVehicleAltitude: root._activeVehicle && !isNaN(root._activeVehicle.coordinate.altitude)
                                                   ? root._activeVehicle.coordinate.altitude + root._activeVehicleHomeTerrainBias : NaN

    Connections {
        target: root.surfaceModel

        function onTerrainDataChanged() {
            root._updateActiveVehicleHomeTerrainBias()
        }
    }

    Connections {
        target: root._activeVehicle

        function onHomePositionChanged() {
            root._updateActiveVehicleHomeTerrainBias()
        }
    }

    GeoMapBuildings {
        scene: root.scene
        surfaceModel: root.surfaceModel
        tiles: OsmBuildings.tiles
    }

    FlyViewBaseStation {
        id: baseStation

        scene: root.scene
        surfaceModel: root.surfaceModel
        isSatelliteMap: root.isSatelliteMap
        vehiclePosition: root._trackedVehicleCoordinate
        launchPin: launchMarker
        compact: root.compact
    }

    // Vehicle home (launch) location
    GeoMapPin {
        id: launchMarker
        objectName: "launchMarker"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinate: root._activeVehicle ? root._activeVehicle.homePosition : QtPositioning.coordinate()
        visible: root._activeVehicle && root._activeVehicle.homePosition.isValid
        belowAnchor: baseStation.placeLaunchBelow
        stemExtension: baseStation.pinExtension
        label: qsTr("L")
    }

    Repeater {
        model: QGroundControl.multiVehicleManager.vehicles

        GeoMapVehicleItem {
            objectName: "flyViewVehicleMarker"
            scene: root.scene
            surfaceModel: root.surfaceModel
            vehicle: object
            size: root.compact ? ScreenTools.defaultFontPixelHeight : ScreenTools.defaultFontPixelHeight * 3
        }
    }

    GeoMapFlightPath {
        scene: root.scene
        surfaceModel: root.surfaceModel
        vehicle: root._activeVehicle
    }

    GeoMapMissionPath {
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        vehicle: root._activeVehicle
        homeTerrainBias: root._activeVehicleHomeTerrainBias
    }

    FlyViewMissionItems {
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        homeTerrainBias: root._activeVehicleHomeTerrainBias
    }

    GeoMapMissionDirectionArrows {
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        homeTerrainBias: root._activeVehicleHomeTerrainBias
    }

    // Allow custom builds to add map items (QGCCorePlugin::customGeoMapItems)
    Repeater {
        model: QGroundControl.corePlugin.customGeoMapItems

        Loader {
            Component.onCompleted: setSource(object.url, {
                customMapObject: object,
                scene: root.scene,
                surfaceModel: root.surfaceModel
            })
        }
    }

    GeoMapGeoFenceVisuals {
        scene: root.scene
        surfaceModel: root.surfaceModel
        geoFenceController: root._geoFenceController
        homePosition: root._activeVehicle && root._activeVehicle.homePosition.isValid ? root._activeVehicle.homePosition : QtPositioning.coordinate()
    }

    // Rally points
    Repeater {
        model: root._rallyPointController ? root._rallyPointController.points : undefined

        GeoMapRallyPoint {
            scene: root.scene
            surfaceModel: root.surfaceModel
            rallyPoint: object
            vehicle: root._activeVehicle
            homeAltitude: root._activeVehicle ? root._activeVehicle.homePosition.altitude : NaN
            homeTerrainBias: root._activeVehicleHomeTerrainBias
        }
    }

    // Proximity sensor arcs per vehicle
    Repeater {
        model: QGroundControl.multiVehicleManager.vehicles

        FlyViewProximityRadar {
            scene: root.scene
            surfaceModel: root.surfaceModel
            vehicle: object
        }
    }

    // ADS-B traffic
    Repeater {
        model: QGroundControl.adsbVehicleManager.adsbVehicles

        GeoMapADSBVehicleItem {
            scene: root.scene
            surfaceModel: root.surfaceModel
            coordinate: object.coordinate
            altitude: object.altitude
            callsign: object.callsign
            heading: object.heading
            alert: object.alert
            size: root.compact ? ScreenTools.defaultFontPixelHeight : ScreenTools.defaultFontPixelHeight * 2.5
            homeTerrainBias: root._activeVehicleHomeTerrainBias
        }
    }

    // Camera trigger points: batched sprite layer (single draw call), since
    // surveys can produce thousands of points
    GeoMapSpriteLayer {
        scene: root.scene
        surfaceModel: root.surfaceModel
        model: root._activeVehicle ? root._activeVehicle.cameraTriggerPoints : null
        sprite: triggerIconSource
        spriteSize: triggerIcon.width

        CameraTriggerIcon { id: triggerIcon }
        ShaderEffectSource {
            id: triggerIconSource
            sourceItem: triggerIcon
            hideSource: true
            // Render at physical resolution: the default (logical-size) texture
            // is upscaled on hidpi displays and looks blurry
            textureSize: Qt.size(triggerIcon.width * Screen.devicePixelRatio, triggerIcon.height * Screen.devicePixelRatio)
        }
    }

    FlyViewGotoMarker {
        id: gotoMarker
        scene: root.scene
        surfaceModel: root.surfaceModel
        vehicleAltitude: root._activeVehicleAltitude
    }

    FlyViewROIMarker {
        scene: root.scene
        surfaceModel: root.surfaceModel
        homeTerrainBias: root._activeVehicleHomeTerrainBias
    }

    FlyViewOrbitVisuals {
        id: orbitVisuals
        scene: root.scene
        surfaceModel: root.surfaceModel
        vehicleAltitude: root._activeVehicleAltitude
        gotoMarkerShown: gotoMarker.indicator.visible
    }
}
