import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// The Plan View map. GeoMapView provides the editorMap contract Plan View and its panels consume (center, zoomLevel,
/// toCoordinate/fromCoordinate, setVisibleRegion, mapClicked, ...).
/// The plan is displayed; the current simple mission item and its loiter radius, the points and loiter radius of the
/// current landing pattern, the home position (while it is selected, being placed, or the launch position of the
/// current takeoff) and the current rally point can be dragged, the current leg can be split, a fence is selected by
/// clicking it, and the selected fence and the breach return point can be edited. The area of the current Survey and
/// the structure polygon of the current Structure Scan are edited with the polygon tools and the centerline of the
/// current Corridor Scan with the polyline tools. Placing a landing pattern is not supported on this map yet.
/// While missionSight is enabled, the stretches of the mission that the terrain hides are marked.
/// The 2D/3D mode and the tilt the map is left in are saved as Plan View settings. The heading is shared with the other
/// views, like the position and zoom (see GeoMapView).
GeoMapView {
    id: root

    property var planMasterController
    property rect centerViewport: Qt.rect(0, 0, width, height) ///< Part of the map not covered by Plan View tools
    property real missionOpacity: 1                            ///< Dims the mission while another layer is edited
    property bool missionInteractive: false                    ///< The current mission item can be dragged on the map
    property bool homeInteractive: false                       ///< Home is being placed: its marker can be dragged
    property real rallyOpacity: 1                              ///< Dims the rally points while another layer is edited
    property bool rallyInteractive: false                      ///< Rally points can be selected and the current one dragged
    property real fenceOpacity: 1                              ///< Dims the fence while another layer is edited
    property bool fenceInteractive: false                      ///< The selected fence can be edited on the map
    property MissionSight missionSight: null                   ///< What the terrain hides of the mission, null: not shown

    property bool missionObserverVisible: false

    /// Place on the mission which the terrain panel's cursor is at, invalid without one
    property var terrainCursorCoordinate: QtPositioning.coordinate()

    /// How long the camera mode and tilt must be unchanged before they are saved. They change every frame of a gesture
    /// or animation; the delay matches the one for the shared map position, zoom and heading.
    readonly property int cameraViewSaveDelayMs: 1000

    /// A polygon or polyline of the current mission item is being traced: map clicks add its vertices and nothing else
    readonly property bool tracingMissionItemArea: missionInteractive && tracing

    // The clicks of a trace are the map's, also over a marker
    readonly property bool _missionPickable: missionInteractive && !tracingMissionItemArea

    readonly property var _missionController: planMasterController ? planMasterController.missionController : null
    readonly property var _terrainProfile: _missionController ? _missionController.terrainProfile : null
    readonly property var _rallyPointController: planMasterController ? planMasterController.rallyPointController : null
    readonly property var _geoFenceController: planMasterController ? planMasterController.geoFenceController : null
    readonly property var _planViewSettings: QGroundControl.settingsManager.planViewSettings
    readonly property var _settingsItem: _missionController && _missionController.visualItems.count > 0
                                         ? _missionController.visualItems.get(0) : null
    readonly property var _plannedHomePosition: _missionController ? _missionController.plannedHomePosition : QtPositioning.coordinate()
    readonly property var _currentItem: _missionController ? _missionController.currentPlanViewItem : null
    // A takeoff away from the launch position (the climb out point of a fixed wing) has the home marker as its launch
    // marker. One on the launch position moves it by its own marker.
    readonly property bool _currentTakeoffAwayFromLaunch: !!_currentItem && _currentItem.isTakeoffItem
                                                          && !_currentItem.launchTakeoffAtSameLocation
    readonly property bool _homeIsLaunchOfCurrentItem: (!!_settingsItem && _settingsItem.isCurrentItem)
                                                       || _currentTakeoffAwayFromLaunch

    property var _missionItemSelectionPanel: null

    /// A mission item marker was picked on the map
    signal itemSelected(int sequenceNumber)
    /// The split button of the current leg was clicked; coordinate is where a waypoint goes
    signal splitRequested(var coordinate)
    /// The breach return point marker was picked on the map
    signal breachReturnPointSelected()
    /// A fence was picked on the map and is now the selected one
    signal fenceSelected()

    function _saveCameraView() {
        _planViewSettings.geoMapCameraMode.rawValue = camera.mode
        _planViewSettings.geoMapCameraTilt.rawValue = camera.tilt
    }

    // Saves a pending change now, at the pose its animations are heading for
    function _flushCameraViewSave() {
        if (cameraViewSaveTimer.running) {
            cameraViewSaveTimer.stop()
            completeCameraAnimations()
            _saveCameraView()
        }
    }

    function _closeMissionItemSelectionPanel() {
        if (_missionItemSelectionPanel) {
            _missionItemSelectionPanel.close()
        }
    }

    /// Makes the fence under a map click the selected one; the smallest when fences overlap, so a fence nested in
    /// another can be picked
    function _selectFenceAt(position) {
        const controller = _geoFenceController
        if (!controller) {
            return
        }
        const coordinate = toCoordinate(position, false /* clipToViewPort */)
        if (!coordinate.isValid) {
            return
        }
        let picked = null
        let pickedArea = Infinity
        for (let i = 0; i < controller.polygons.count; i++) {
            const polygon = controller.polygons.get(i)
            // Clicks while tracing add vertices to the traced polygon
            if (polygon.traceMode) {
                return
            }
            const area = Math.abs(polygon.area)
            if (area < pickedArea && polygon.containsCoordinate(coordinate)) {
                picked = polygon
                pickedArea = area
            }
        }
        for (let i = 0; i < controller.circles.count; i++) {
            const circle = controller.circles.get(i)
            const radius = circle.radius.rawValue
            const area = Math.PI * radius * radius
            if (area < pickedArea && circle.center.distanceTo(coordinate) <= radius) {
                picked = circle
                pickedArea = area
            }
        }
        if (picked && mainWindow.allowViewSwitch()) {
            if (!picked.interactive) {
                controller.clearAllInteractive()
                picked.interactive = true
            }
            fenceSelected()
        }
    }

    onMapClicked: (position) => {
        if (fenceInteractive) {
            _selectFenceAt(position)
        }
    }

    allowGCSLocationCenter: true
    allowVehicleLocationCenter: true
    // The plan is edited away from the vehicle: only the one-time centering applies
    followOffscreenVehicle: false
    showGCSLocation: false

    // Hang the eye below its anchor so it can be dragged separately from Home at the same coordinate.
    Loader {
        active: root.missionObserverVisible && !!root.missionSight && root.missionSight.enabled

        sourceComponent: GeoMapPin {
            objectName: "planView_sightObserverPin"
            scene: root.scene
            surfaceModel: root.surfaceModel
            coordinate: root.missionSight.observerPosition
            visible: coordinate.isValid
            color: QGroundControl.globalPalette.mapMissionHidden
            iconSource: "/res/line-of-sight.svg"
            belowAnchor: true
            opacity: root.missionOpacity
            pickable: root._missionPickable
            draggable: true
            onDragged: (coordinate) => root.missionSight.observer = coordinate
        }
    }

    GeoMapPin {
        objectName: "planView_homeMarker"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinate: root._plannedHomePosition
        visible: root._plannedHomePosition.isValid
        label: qsTr("H")
        pickable: root._missionPickable || root.homeInteractive
        draggable: !root._missionController.homePositionFromVehicle
                   && (root.homeInteractive || (root.missionInteractive && root._homeIsLaunchOfCurrentItem))

        // While home is being placed there is no mission item to select
        onClicked: {
            if (root.missionInteractive && root._settingsItem) {
                root.itemSelected(root._settingsItem.sequenceNumber)
            }
        }
        // The drag only moves home horizontally, keeping its altitude: the ground pick has none
        onDragged: (coordinate) => root._missionController.setHomePosition(QtPositioning.coordinate(
                       coordinate.latitude, coordinate.longitude, root._plannedHomePosition.altitude))
    }

    Repeater {
        model: QGroundControl.multiVehicleManager.vehicles

        GeoMapVehicleItem {
            scene: root.scene
            surfaceModel: root.surfaceModel
            vehicle: object
        }
    }

    GeoMapMissionPath {
        id: missionPath
        objectName: "geoMapMissionPath"
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        vehicle: root.planMasterController ? root.planMasterController.controllerVehicle : null
        plannedHomePosition: root._plannedHomePosition
        terrainProfile: root._terrainProfile
        lowColor: QGroundControl.globalPalette.mapTerrainClearanceLow
        opacity: root.missionOpacity
    }

    // The same for the legs inside surveys and other patterns, which draw them without colors
    GeoMapPathRibbon {
        objectName: "planView_patternLowPath"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._terrainProfile ? root._terrainProfile.patternLowPath : []
        lineWidth: ScreenTools.defaultFontPixelHeight / 3
        lineColor: QGroundControl.globalPalette.mapTerrainClearanceLow
        node3DOpacity: root.missionOpacity
    }

    GeoMapPathRibbon {
        objectName: "planView_patternHitPath"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._terrainProfile ? root._terrainProfile.patternHitPath : []
        lineWidth: ScreenTools.defaultFontPixelHeight / 3
        lineColor: QGroundControl.globalPalette.mapTerrainClearanceHit
        throughTerrain: true
        node3DOpacity: root.missionOpacity
    }

    GeoMapItem {
        objectName: "planView_terrainCursor"
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        crossfade3D: false
        coordinate: root.terrainCursorCoordinate
        width: ScreenTools.defaultFontPixelHeight
        height: width
        anchorPoint: Qt.point(width / 2, height / 2)
        visible: root.terrainCursorCoordinate.isValid
        z: 1

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.color: "black"
            border.width: ScreenTools.defaultFontPixelHeight / 4

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: width / 2
                color: "transparent"
                border.color: "white"
                border.width: parent.border.width - 2
            }
        }
    }

    // The stretches of the mission that the terrain hides, on both sides of the mission path
    Loader {
        active: !!root.missionSight && root.missionSight.enabled

        sourceComponent: GeoMapPathRibbon {
            objectName: "planView_sightHiddenRibbon"
            scene: root.scene
            surfaceModel: root.surfaceModel
            coordinates: root.missionSight.hiddenPath
            visible: coordinates.length > 0
            lineWidth: missionPath.lineWidth * 4
            // Half a pixel of overlap on each side, so that no ground shows between the two
            innerWidth: missionPath.lineWidth - 1
            lineColor: QGroundControl.globalPalette.mapMissionHidden
            node3DOpacity: root.missionOpacity
        }
    }

    // Under the mission item markers, so that on a short leg the markers at its ends still take their clicks and drags
    GeoMapMissionSplitIndicator {
        scene: root.scene
        surfaceModel: root.surfaceModel
        // Only while the mission is being edited, and not over the clicks of a trace
        missionController: root._missionPickable ? root._missionController : null
        minimumLegLength: missionItems.groupingDistance * 2

        onClicked: (coordinate) => root.splitRequested(coordinate)
    }

    GeoMapMissionItems {
        id: missionItems
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        opacity: root.missionOpacity
        interactive: root.missionInteractive
        pickable: root._missionPickable
        mapView: root
        areaShowsTerrainCollision: false
        onItemClicked: (item) => root.itemSelected(item.sequenceNumber)
        // Dragging only moves the item horizontally: its altitude is kept apart from its coordinate
        onItemDragged: (item, coordinate) => item.coordinate = QtPositioning.coordinate(coordinate.latitude, coordinate.longitude)
        // The launch position is the home position, which does not mark the plan as changed by itself
        onLaunchPositionDragged: (item, coordinate) => {
            item.launchCoordinate = QtPositioning.coordinate(coordinate.latitude, coordinate.longitude,
                                                             item.launchCoordinate.altitude)
            root._missionController.dirty = true
        }
        onGroupClicked: (items, marker) => {
            root._closeMissionItemSelectionPanel()
            const topLeft = marker.mapToItem(globals.parent, 0, 0)
            root._missionItemSelectionPanel = missionItemSelectionPanelComponent.createObject(mainWindow, {
                clickRect: Qt.rect(topLeft.x, topLeft.y, marker.width, marker.height),
                groupItems: items
            })
            if (root._missionItemSelectionPanel) {
                root._missionItemSelectionPanel.open()
            }
        }
        onGroupsInvalidated: root._closeMissionItemSelectionPanel()
    }

    GeoMapMissionDirectionArrows {
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root._missionController
        opacity: root.missionOpacity
    }

    GeoMapGeoFenceVisuals {
        objectName: "planView_geoFenceMapVisuals"
        scene: root.scene
        surfaceModel: root.surfaceModel
        geoFenceController: root._geoFenceController
        homePosition: root._plannedHomePosition
        opacity: root.fenceOpacity
        interactive: root.fenceInteractive
        mapView: root

        onBreachReturnPointClicked: root.breachReturnPointSelected()
        onFenceClicked: {
            if (mainWindow.allowViewSwitch()) {
                root.fenceSelected()
            }
        }
    }

    Repeater {
        model: root._rallyPointController ? root._rallyPointController.points : undefined

        GeoMapRallyPoint {
            scene: root.scene
            surfaceModel: root.surfaceModel
            rallyPoint: object
            vehicle: root.planMasterController ? root.planMasterController.controllerVehicle : null
            homeAltitude: root._plannedHomePosition.altitude
            checked: root.rallyInteractive && object === root._rallyPointController.currentRallyPoint
            opacity: root.rallyOpacity
            node3DOpacity: root.rallyOpacity
            pickable: root.rallyInteractive
            draggable: checked

            onClicked: {
                if (mainWindow.allowViewSwitch()) {
                    root._rallyPointController.currentRallyPoint = object
                }
            }
            // The drag only moves the point horizontally, keeping its altitude
            onDragged: (coordinate) => object.coordinate = QtPositioning.coordinate(coordinate.latitude, coordinate.longitude, object.coordinate.altitude)
            // A PX4 AMSL altitude is the ground height under the point, so it is read again where the point lands
            onDragFinished: {
                const vehicle = root.planMasterController.controllerVehicle
                if (vehicle && vehicle.px4Firmware && object.altitudeFrame === QGroundControl.AltitudeFrameAbsolute) {
                    object.useTerrainAltitude()
                }
            }
        }
    }

    Component {
        id: missionItemSelectionPanelComponent

        MissionItemSelectionPanel {
            id: missionItemSelectionPanel

            onItemSelected: (sequenceNumber) => root.itemSelected(sequenceNumber)
            onClosed: {
                if (root._missionItemSelectionPanel === missionItemSelectionPanel) {
                    root._missionItemSelectionPanel = null
                }
                destroy()
            }
        }
    }

    // The picker lists the old mission's items: close it when the mission is replaced
    Connections {
        target: root._missionController

        function onVisualItemsReset() {
            root._closeMissionItemSelectionPanel()
        }
    }

    Timer {
        id: cameraViewSaveTimer
        interval: root.cameraViewSaveDelayMs
        onTriggered: root._saveCameraView()
    }

    Connections {
        target: root.camera

        function onModeChanged() {
            cameraViewSaveTimer.restart()
        }

        function onTiltChanged() {
            cameraViewSaveTimer.restart()
        }
    }

    Component.onCompleted: {
        // An unknown stored mode falls back to 2D, as in restoreCameraView
        const mode = (_planViewSettings.geoMapCameraMode.rawValue === GeoMapCamera.Mode3D)
                     ? GeoMapCamera.Mode3D : GeoMapCamera.Mode2D
        restoreCameraView(mode, QGroundControl.flightMapHeading, _planViewSettings.geoMapCameraTilt.rawValue)
        // Restoring is not a change to save
        cameraViewSaveTimer.stop()
    }

    Component.onDestruction: _flushCameraViewSave()
}
