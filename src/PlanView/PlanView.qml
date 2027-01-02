import QtPositioning
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

import QGroundControl
import QGroundControl.FlightMap
import QGroundControl.Controls
import QGroundControl.Geo
import QGroundControl.Toolbar

Item {
    id: _root

    readonly property int   _decimalPlaces: 8
    readonly property real  _margin: ScreenTools.defaultFontPixelHeight * 0.5
    readonly property real  _toolsMargin: ScreenTools.defaultFontPixelWidth * 0.75
    readonly property real  _rightPanelWidth: Math.min(width / 3, ScreenTools.defaultFontPixelWidth * 30)

    property var    _planMasterController: planMasterController
    property var    _missionController: _planMasterController.missionController
    property var    _geoFenceController: _planMasterController.geoFenceController
    property var    _rallyPointController: _planMasterController.rallyPointController
    property var    _visualItems: _missionController.visualItems
    property bool   _singleComplexItem: _missionController.complexMissionItems.length === 1
    property int    _editingLayer: _layerMission
    property var    _appSettings: QGroundControl.settingsManager.appSettings
    property var    _planViewSettings: QGroundControl.settingsManager.planViewSettings
    property bool   _addROIOnClick: false
    property bool   _addWaypointOnClick: false

    readonly property var   editorMap: geoMap
    readonly property real  _nonInteractiveOpacity: 0.5
    readonly property real  _leftToolWidth: toolStrip.x + toolStrip.width
    readonly property real  _rightToolWidth: rightPanel.width + rightPanel.anchors.rightMargin
    // This is the center rectangle of the map which is not obscured by tools
    readonly property rect  _centerViewport: Qt.rect(_leftToolWidth + _margin, _margin, mainPlanViewArea.width - _leftToolWidth - _rightToolWidth - (_margin * 2), (missionStatus.visible ? missionStatus.y : mainPlanViewArea.height - _margin) - _margin)

    // The altitudes of a mission on the ground or in the water are not those of a flight
    readonly property bool _planFlies: !_planMasterController.controllerVehicle.rover && !_planMasterController.controllerVehicle.sub

    readonly property int _layerMission: PlanEditLayers.layerMission
    readonly property int _layerPlan: PlanEditLayers.layerPlan
    readonly property int _layerFence: PlanEditLayers.layerFence
    readonly property int _layerRally: PlanEditLayers.layerRally

    onVisibleChanged: {
        if (visible && editorMap) {
            editorMap.zoomLevel = QGroundControl.flightMapZoom
            editorMap.center    = QGroundControl.flightMapPosition
        }
    }

    Connections {
        target: planToolBar
        function onToolbarButtonClicked() {
            _addWaypointOnClick = false
            _addROIOnClick = false
        }
    }

    function mapCenter() {
        var coordinate = editorMap.center
        coordinate.latitude  = coordinate.latitude.toFixed(_decimalPlaces)
        coordinate.longitude = coordinate.longitude.toFixed(_decimalPlaces)
        coordinate.altitude  = coordinate.altitude.toFixed(_decimalPlaces)
        return coordinate
    }

    function _onEditorMapClicked(mouse) {
        // Take focus to close any previous editing
        editorMap.focus = true

        if (!mainWindow.allowViewSwitch()) {
            return
        }
        var coordinate = editorMap.toCoordinate(Qt.point(mouse.x, mouse.y), false /* clipToViewPort */)
        if (!coordinate.isValid) {
            return
        }
        coordinate.latitude = coordinate.latitude.toFixed(_decimalPlaces)
        coordinate.longitude = coordinate.longitude.toFixed(_decimalPlaces)
        coordinate.altitude = coordinate.altitude.toFixed(_decimalPlaces)

        switch (_editingLayer) {
        case _layerPlan:
            _missionController.setHomePosition(coordinate)
            break
        case _layerMission:
            if (_addROIOnClick) {
                _addROIOnClick = false
                if (_missionController.isROIActive) {
                    var pos = Qt.point(mouse.x, mouse.y)
                    // For some strange reason using mainWindow in mapToItem doesn't work, so we use globals.parent instead which also gets us mainWindow
                    pos = editorMap.mapToItem(globals.parent, pos)
                    var dropPanel = insertOrCancelROIDropPanelComponent.createObject(mainWindow, { mapClickCoord: coordinate, clickRect: Qt.rect(pos.x, pos.y, 0, 0) })
                    dropPanel.open()
                } else {
                    insertROIAfterCurrent(coordinate)
                }
            } else if (_addWaypointOnClick) {
                insertSimpleItemAfterCurrent(coordinate)
            }
            break
        case _layerRally:
            if (_rallyPointController.supported) {
                _rallyPointController.addPoint(coordinate)
            }
            break
        }
    }

    function _onMapItemSelected(sequenceNumber) {
        if (!mainWindow.allowViewSwitch()) {
            return
        }
        _missionController.setCurrentPlanViewSeqNum(sequenceNumber, false)
        rightPanel.showItemInspector()
    }

    MapFitFunctions {
        id: mapFitFunctions
        map: editorMap
        usePlannedHomePosition: true
        planMasterController: _planMasterController
    }

    PlanMasterController {
        id: planMasterController
        flyView: false

        Component.onCompleted: {
            _planMasterController.start()
            _missionController.setCurrentPlanViewSeqNum(0, true)
        }

        function waitingOnIncompleteDataMessage(save) {
            var saveOrUpload = save ? qsTr("Save") : qsTr("Upload")
            QGroundControl.showMessageDialog(_root, qsTr("Unable to %1").arg(saveOrUpload), qsTr("Plan has incomplete items. Complete all items and %1 again.").arg(saveOrUpload))
        }

        function waitingOnTerrainDataMessage(save) {
            var saveOrUpload = save ? qsTr("Save") : qsTr("Upload")
            QGroundControl.showMessageDialog(_root, qsTr("Unable to %1").arg(saveOrUpload), qsTr("Plan is waiting on terrain data from server for correct altitude values."))
        }

        function checkReadyForSaveUpload(save) {
            if (readyForSaveState() == VisualMissionItem.NotReadyForSaveData) {
                waitingOnIncompleteDataMessage(save)
                return false
            } else if (readyForSaveState() == VisualMissionItem.NotReadyForSaveTerrain) {
                waitingOnTerrainDataMessage(save)
                return false
            }
            return true
        }

        function upload() {
            if (!checkReadyForSaveUpload(false /* save */)) {
                return
            }
            switch (_missionController.sendToVehiclePreCheck()) {
                case MissionController.SendToVehiclePreCheckStateOk: sendToVehicle()
                    break
                case MissionController.SendToVehiclePreCheckStateActiveMission: QGroundControl.showMessageDialog(_root, qsTr("Send To Vehicle"), qsTr("Current mission must be paused prior to uploading a new Plan"))
                    break
                case MissionController.SendToVehiclePreCheckStateFirwmareVehicleMismatch: QGroundControl.showMessageDialog(_root, qsTr("Plan Upload"),
                                                 qsTr("This Plan was created for a different firmware or vehicle type than the firmware/vehicle type of vehicle you are uploading to. " +
                                                      "This can lead to errors or incorrect behavior. " +
                                                      "It is recommended to recreate the Plan for the correct firmware/vehicle type.\n\n" +
                                                      "Click 'Ok' to upload the Plan anyway."),
                                                 Dialog.Ok | Dialog.Cancel,
                                                 function() { _planMasterController.sendToVehicle() })
                    break
            }
        }

        function loadFromSelectedFile() {
            fileDialog.title =          qsTr("Select Plan File")
            fileDialog.planFiles =      true
            fileDialog.nameFilters =    _planMasterController.loadNameFilters
            fileDialog.openForLoad()
        }

        function saveToSelectedFile() {
            if (!checkReadyForSaveUpload(true /* save */)) {
                return
            }
            fileDialog.title =          qsTr("Save Plan")
            fileDialog.planFiles =      true
            fileDialog.nameFilters =    _planMasterController.saveNameFilters
            fileDialog.openForSave()
        }

        // Once the panel has moved to the tab of the new items, which it does later: the mission status of the
        // Mission tab takes part of the map
        function fitViewportToItems() {
            Qt.callLater(() => mapFitFunctions.fitMapViewportToMissionItems())
        }

        function saveKmlToSelectedFile() {
            if (!checkReadyForSaveUpload(true /* save */)) {
                return
            }
            fileDialog.title =          qsTr("Save KML")
            fileDialog.planFiles =      false
            fileDialog.nameFilters =    ShapeFileHelper.fileDialogKMLFilters
            fileDialog.openForSave()
        }
    }

    MissionSight {
        id: sight
        missionController: _root._missionController
        enabled: sightButton.checked && _root._planFlies
        observerHeight: _root._planViewSettings.sightObserverHeight.rawValue
        useObstacles: _root._planViewSettings.sightUseObstacles.rawValue
        obstacleFolder: _root._planViewSettings.sightObstacleFolder.rawValue
    }

    Connections {
        target: _missionController

        function onVisualItemsReset() {
            sightPanel.observerShown = false
        }

        function onNewItemsFromVehicle() {
            if (_visualItems && _visualItems.count !== 1) {
                _planMasterController.fitViewportToItems()
            }
            _missionController.setCurrentPlanViewSeqNum(0, true)
        }
    }

    function _bringObserverIntoView() {
        if (!sight.enabled || !sightPanel.observerShown || !sight.observerPosition.isValid) {
            return
        }
        const pin = sight.observerPosition
        const ground = QtPositioning.coordinate(pin.latitude, pin.longitude, editorMap.surfaceModel.terrainHeightAt(pin))
        const position = editorMap.fromCoordinate(ground, false /* clipToViewPort */)
        const view = _centerViewport
        const margin = ScreenTools.defaultFontPixelHeight
        if (!isFinite(position.x) || !isFinite(position.y) || position.x < view.left + margin || position.x > view.right - margin
                || position.y < view.top || position.y > view.bottom - 2 * margin) {
            const middle = Qt.point(view.x + view.width / 2, view.y + view.height / 2)
            editorMap.center = editorMap._centerForCoordinateAt(ground, middle)
        }
    }

    function _splitCurrentLeg(coordinate) {
        if (!mainWindow.allowViewSwitch()) {
            return
        }
        _missionController.insertSimpleMissionItem(coordinate, _missionController.currentPlanViewVIIndex,
                                                   true /* makeCurrentItem */)
    }

    function insertSimpleItemAfterCurrent(coordinate) {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertSimpleMissionItem(coordinate, nextIndex, true /* makeCurrentItem */)
    }

    function insertROIAfterCurrent(coordinate) {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertROIMissionItem(coordinate, nextIndex, true /* makeCurrentItem */)
    }

    function insertCancelROIAfterCurrent() {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertCancelROIMissionItem(nextIndex, true /* makeCurrentItem */)
    }

    function insertComplexItemAfterCurrent(complexItemName) {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertComplexMissionItem(complexItemName, mapCenter(), nextIndex, true /* makeCurrentItem */)
    }

    function insertTakeoffItemAfterCurrent() {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertTakeoffItem(mapCenter(), nextIndex, true /* makeCurrentItem */)
    }

    function insertVTOLMulticopterTakeoffItemAfterCurrent() {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertVTOLMulticopterTakeoffItem(mapCenter(), nextIndex, true /* makeCurrentItem */)
    }

    function insertLandItemAfterCurrent() {
        var nextIndex = _missionController.currentPlanViewVIIndex + 1
        _missionController.insertLandItem(mapCenter(), nextIndex, true /* makeCurrentItem */)
    }

    function _landButtonText() {
        // Must mirror MissionController::insertLandItem: only fixed-wing/VTOL get landing patterns
        if (!_planMasterController.controllerVehicle.fixedWing && !_planMasterController.controllerVehicle.vtol) {
            return qsTr("Return")
        }
        if (_missionController.isInsertLandValid && _missionController.hasLandItem) {
            return qsTr("Alt Land")
        }
        return qsTr("Land")
    }

    QGCFileDialog {
        id: fileDialog
        folder: _appSettings ? _appSettings.missionSavePath : ""

        property bool planFiles: true    ///< true: working with plan files, false: working with kml file

        onAcceptedForSave: (file) => {
            if (planFiles) {
                if (_planMasterController.saveToFile(file)) {
                    close()
                }
            } else {
                _planMasterController.saveToKml(file)
                close()
            }
        }

        onAcceptedForLoad: (file) => {
            _planMasterController.loadFromFile(file)
            _planMasterController.fitViewportToItems()
            _missionController.setCurrentPlanViewSeqNum(0, true)
            close()
        }
    }

    PlanViewToolBar {
        id: planToolBar
        planMasterController: _planMasterController
        statusHint: {
            if (_editingLayer === _layerPlan) {
                if (_missionController.homePositionFromVehicle) {
                    return qsTr("Home is set from the vehicle and can't be moved")
                }
                return _missionController.homePositionSet ? qsTr("Click in map to move Home") : qsTr("Click in map to set Home")
            }
            if (_editingLayer === _layerRally) {
                return qsTr("Click in map to add rally points")
            }
            if (_editingLayer === _layerMission && sight.enabled && sightPanel.observerShown && !sight.observer.isValid) {
                return qsTr("Drag the pin to where you will stand")
            }
            return ""
        }
    }

    Item {
        id: mainPlanViewArea
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: planToolBar.bottom
        anchors.bottom: parent.bottom

        PlanViewGeoMap {
            id: geoMap
            objectName: "planView_map"
            anchors.fill: parent
            planMasterController: _root._planMasterController
            centerViewport: _root._centerViewport
            missionOpacity: _root._editingLayer == _root._layerMission ? 1 : _root._nonInteractiveOpacity
            missionInteractive: _root._editingLayer == _root._layerMission
            homeInteractive: _root._editingLayer == _root._layerPlan
            rallyOpacity: _root._editingLayer == _root._layerRally ? 1 : _root._nonInteractiveOpacity
            rallyInteractive: _root._editingLayer == _root._layerRally
            fenceOpacity: _root._editingLayer == _root._layerFence ? 1 : _root._nonInteractiveOpacity
            fenceInteractive: _root._editingLayer == _root._layerFence
            missionSight: sight
            missionObserverVisible: sightPanel.observerShown
            showControls: true
            showScale: true
            controlsLeftMargin: _root._leftToolWidth + _root._toolsMargin
            controlsTopMargin: _root._toolsMargin
            terrainCursorCoordinate: terrainStatus.cursorCoordinate

            onMapClicked: (mouse) => {
                if (!geoMap.tracingMissionItemArea) {
                    _root._onEditorMapClicked(mouse)
                }
            }
            onItemSelected: (sequenceNumber) => _root._onMapItemSelected(sequenceNumber)
            onSplitRequested: (coordinate) => _root._splitCurrentLeg(coordinate)
            onBreachReturnPointSelected: rightPanel.showBreachReturnPoint()
            onFenceSelected: rightPanel.showFenceInspector()
        }

        //-----------------------------------------------------------
        // Left tool strip
        ToolStrip {
            id: toolStrip
            anchors.margins: _toolsMargin
            anchors.left: parent.left
            anchors.top: parent.top
            z: QGroundControl.zOrderWidgets
            maxHeight: parent.height - toolStrip.y
            visible: _editingLayer == _layerMission

            property bool _isMissionLayer: _editingLayer == _layerMission

            Binding {
                target: waypointButton
                property: "checked"
                value: _addWaypointOnClick
            }

            Binding {
                target: roiButton
                property: "checked"
                value: _addROIOnClick
            }

            ToolStripActionList {
                id: toolStripActionList
                model: [
                    ToolStripAction {
                        objectName: "planToolStrip_takeoffButton"
                        text: qsTr("Takeoff")
                        iconSource: "/res/takeoff.svg"
                        enabled: _missionController.isInsertTakeoffValid
                        visible: toolStrip._isMissionLayer && !_planMasterController.controllerVehicle.rover
                        dropPanelComponent: _planMasterController.controllerVehicle.supports.vtolMulticopterTakeoff
                                            ? vtolTakeoffDropPanel
                                            : null
                        onTriggered: {
                            insertTakeoffItemAfterCurrent()
                        }
                    },
                    ToolStripAction {
                        objectName: "planToolStrip_patternButton"
                        text: _singleComplexItem ? _missionController.complexMissionItems[0].translatedName : qsTr("Pattern")
                        iconSource: "/qmlimages/MapDrawShape.svg"
                        enabled: _missionController.flyThroughCommandsAllowed
                        visible: toolStrip._isMissionLayer && _missionController.complexMissionItems.length > 0
                        dropPanelComponent: _singleComplexItem ? undefined : patternDropPanel
                        onTriggered: {
                            if (_singleComplexItem) {
                                insertComplexItemAfterCurrent(_missionController.complexMissionItems[0].canonicalName)
                            }
                        }
                    },
                    ToolStripAction {
                        id: waypointButton
                        objectName: "planToolStrip_waypointButton"
                        text: qsTr("Waypoint")
                        iconSource: "/res/waypoint.svg"
                        enabled: _missionController.flyThroughCommandsAllowed
                        visible: toolStrip._isMissionLayer
                        checkable: true
                        onTriggered: {
                            _addWaypointOnClick = !_addWaypointOnClick
                            if (_addWaypointOnClick) {
                                _addROIOnClick = false
                                // Arming an insert tool leaves template-creation mode, otherwise
                                // map clicks keep moving the home position instead of inserting
                                _planMasterController.userSelectedManualCreation = true
                            }
                        }
                    },
                    ToolStripAction {
                        id: roiButton
                        objectName: "planToolStrip_roiButton"
                        text: _missionController.isROIActive ? qsTr("Cancel ROI") : qsTr("ROI")
                        iconSource: "/qmlimages/roi.svg"
                        enabled: _missionController.isInsertROIValid
                        visible: toolStrip._isMissionLayer && _planMasterController.controllerVehicle.supports.roiMode
                        checkable: true
                        onTriggered: {
                            _addROIOnClick = !_addROIOnClick
                            if (_addROIOnClick) {
                                _addWaypointOnClick = false
                                _planMasterController.userSelectedManualCreation = true
                            }
                        }
                    },
                    ToolStripAction {
                        objectName: "planToolStrip_landButton"
                        text: _landButtonText()
                        iconSource: "/res/rtl.svg"
                        enabled: _missionController.isInsertLandValid
                        visible: toolStrip._isMissionLayer
                        onTriggered: {
                            insertLandItemAfterCurrent()
                        }
                    },
                    ToolStripAction {
                        objectName: "planToolStrip_statsButton"
                        text: qsTr("Stats")
                        iconSource: missionStatus.terrainWarning ? "/qmlimages/Yield.svg" : "/res/chevron-double-right.svg"
                        fullColorIcon: missionStatus.terrainWarning
                        visible: missionStatus.hidden && QGroundControl.corePlugin.options.showMissionStatus
                        onTriggered: missionStatus.showMissionStatus()
                    }
                ]
            }

            model: toolStripActionList.model
        }

        PlanViewRightPanel {
            id: rightPanel
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            width: _rightPanelWidth
            planMasterController: _planMasterController
            editorMap: _root.editorMap
            onEditingLayerChangeRequested: (layer) => _editingLayer = layer
        }

        RowLayout {
            id: missionStatus
            anchors.margins: _toolsMargin
            anchors.left: _calcLeftAnchor()
            anchors.right: rightPanel.left
            // Keeps clear of the panel's open/close button, which shares the bottom edge of the map
            anchors.rightMargin: _toolsMargin + rightPanel.toggleWidth
            anchors.bottom: parent.bottom
            spacing: 0
            visible: !hidden && _editingLayer == _layerMission && QGroundControl.corePlugin.options.showMissionStatus

            readonly property bool hidden: _planViewSettings.showMissionItemStatus.rawValue ? false : true
            readonly property bool terrainWarning: _missionController.terrainProfile ? _missionController.terrainProfile.places.length > 0 : false

            function showMissionStatus() {
                _planViewSettings.showMissionItemStatus.rawValue = true
            }

            function _calcLeftAnchor() {
                let bottomOfToolStrip = toolStrip.y + toolStrip.height
                let largestStatsHeight = Math.max(terrainStatus.height, missionStats.height)
                if (bottomOfToolStrip + largestStatsHeight > parent.height - missionStatus.anchors.margins) {
                    return toolStrip.right
                }
                return parent.left
            }

            function _toggleMissionStatusVisibility() {
                _planViewSettings.showMissionItemStatus.rawValue = _planViewSettings.showMissionItemStatus.rawValue ? false : true
            }

            ColumnLayout {
                id: missionStatsButtonLayout
                Layout.alignment: Qt.AlignBottom
                spacing: 0

                property real _buttonImplicitWidth: ScreenTools.defaultFontPixelHeight * 1.5
                property real _buttonImageMargins: _buttonImplicitWidth * 0.15

                PlanPanelIconButton {
                    id: sightButton
                    objectName: "planView_sightButton"
                    Layout.bottomMargin: _root._toolsMargin
                    implicitHeight: missionStatsButtonLayout._buttonImplicitWidth
                    padding: missionStatsButtonLayout._buttonImageMargins
                    iconSource: "/res/line-of-sight.svg"
                    accessibleName: qsTr("Line of sight")
                    checkable: true
                    visible: _root._planFlies
                    ToolTip.text: accessibleName
                    ToolTip.visible: hovered
                }

                Rectangle {
                    id: terrainButton
                    implicitWidth: missionStatsButtonLayout._buttonImplicitWidth
                    implicitHeight: implicitWidth
                    color: checked ? QGroundControl.globalPalette.accent : QGroundControl.globalPalette.windowCard

                    property bool checked: true

                    QGCColoredImage {
                        anchors.margins: missionStatsButtonLayout._buttonImageMargins
                        anchors.fill: parent
                        source: "/res/terrain.svg"
                        color: parent.checked ? QGroundControl.globalPalette.accentText : QGroundControl.globalPalette.textPrimary
                        visible: !terrainWarningImage.visible
                    }

                    Image {
                        id: terrainWarningImage
                        objectName: "planView_terrainButtonWarning"
                        anchors.margins: missionStatsButtonLayout._buttonImageMargins
                        anchors.fill: parent
                        source: "/qmlimages/Yield.svg"
                        sourceSize.height: height
                        fillMode: Image.PreserveAspectFit
                        visible: !terrainButton.checked && missionStatus.terrainWarning
                    }

                    QGCMouseArea {
                        anchors.fill: parent
                        onClicked: {
                            terrainButton.checked = true
                            missionStatsButton.checked = false
                        }
                    }
                }

                Rectangle {
                    id: missionStatsButton
                    implicitWidth: missionStatsButtonLayout._buttonImplicitWidth
                    implicitHeight: implicitWidth
                    color: checked ? QGroundControl.globalPalette.accent : QGroundControl.globalPalette.windowCard

                    property bool checked: false

                    QGCColoredImage {
                        anchors.margins: missionStatsButtonLayout._buttonImageMargins
                        anchors.fill: parent
                        source: "/res/sliders.svg"
                        color: parent.checked ? QGroundControl.globalPalette.accentText : QGroundControl.globalPalette.textPrimary
                    }

                    QGCMouseArea {
                        anchors.fill: parent
                        onClicked: {
                            missionStatsButton.checked = true
                            terrainButton.checked = false
                        }
                    }
                }

                Rectangle {
                    id: bottomStatusOpenCloseButton
                    implicitWidth: missionStatsButtonLayout._buttonImplicitWidth
                    implicitHeight: implicitWidth
                    color: QGroundControl.globalPalette.windowCard

                    QGCColoredImage {
                        anchors.margins: missionStatsButtonLayout._buttonImageMargins
                        anchors.fill: parent
                        source: "/res/chevron-double-left.svg"
                        color: QGroundControl.globalPalette.textPrimary
                    }

                    QGCMouseArea {
                        anchors.fill: parent
                        onClicked: missionStatus._toggleMissionStatusVisibility()
                    }
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignBottom
                Layout.fillWidth: true
                Layout.fillHeight: false
                spacing: 0

                MissionSightPanel {
                    id: sightPanel
                    objectName: "planView_sightPanel"
                    Layout.fillWidth: true
                    // Beside the tool strip, so that no other item has to make room for it. The button that was just pressed stays
                    // under the finger.
                    Layout.leftMargin: Math.max(0, _root._leftToolWidth + _root._toolsMargin - missionStatus.x - missionStatsButtonLayout.width)
                    Layout.maximumHeight: mainPlanViewArea.height * 0.5     // Scrolls beyond this
                    missionSight: sight
                    visible: sight.enabled
                    onObserverShownChanged: {
                        if (observerShown) {
                            Qt.callLater(_root._bringObserverIntoView)
                        }
                    }
                }

                TerrainStatus {
                    id: terrainStatus
                    objectName: "planView_terrainStatus"
                    Layout.fillWidth: true
                    maximumHeight: mainPlanViewArea.height * (sightPanel.visible ? 0.4 : 0.6)
                    missionController: _missionController
                    missionSight: sight
                    visible: terrainButton.checked
                    onSetCurrentSeqNum: (seqNum) => _missionController.setCurrentPlanViewSeqNum(seqNum, true)
                    onShowOnMap: (coordinate) => editorMap.center = coordinate
                }

                MissionStats {
                    id: missionStats
                    Layout.fillWidth: true
                    visible: missionStatsButton.checked
                    planMasterController: _root._planMasterController
                }
            }
        }
    }

        //- ToolStrip ToolStripDropPanel Components

    Component {
        id: patternDropPanel

        ColumnLayout {
            spacing: ScreenTools.defaultFontPixelWidth * 0.5

            QGCLabel { text: qsTr("Create complex pattern:") }

            Repeater {
                model: _missionController.complexMissionItems

                QGCButton {
                    text: modelData.translatedName
                    Layout.fillWidth: true

                    onClicked: {
                        insertComplexItemAfterCurrent(modelData.canonicalName)
                        dropPanel.hide()
                    }
                }
            }
        } // Column
    }

    Component {
        id: vtolTakeoffDropPanel

        ColumnLayout {
            spacing: ScreenTools.defaultFontPixelWidth * 0.5

            QGCLabel { text: qsTr("Choose takeoff mode:") }

            QGCButton {
                objectName: "planTakeoff_vtolButton"
                text: qsTr("VTOL takeoff")
                Layout.fillWidth: true
                primary: true

                onClicked: {
                    insertTakeoffItemAfterCurrent()
                    dropPanel.hide()
                }
            }

            QGCButton {
                objectName: "planTakeoff_mcButton"
                text: qsTr("Multicopter takeoff")
                Layout.fillWidth: true

                onClicked: {
                    insertVTOLMulticopterTakeoffItemAfterCurrent()
                    dropPanel.hide()
                }
            }
        }
    }

    Component {
        id: insertOrCancelROIDropPanelComponent

        DropPanel {
            id: insertOrCancelROIDropPanel
            onClosed: destroy()

            property var mapClickCoord

            sourceComponent: Component {
                ColumnLayout {
                    spacing: ScreenTools.defaultFontPixelWidth / 2

                    QGCButton {
                        Layout.fillWidth: true
                        text: qsTr("Insert ROI")

                        onClicked: {
                            insertOrCancelROIDropPanel.close()
                            insertROIAfterCurrent(mapClickCoord)
                        }
                    }

                    QGCButton {
                        Layout.fillWidth: true
                        text: qsTr("Insert Cancel ROI")

                        onClicked: {
                            insertOrCancelROIDropPanel.close()
                            insertCancelROIAfterCurrent()
                        }
                    }
                }
            }
        }
    }
}
