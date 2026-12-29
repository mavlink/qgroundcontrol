import QtQuick
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.FlightMap
import QGroundControl.GeoMap

// This is the ui overlay layer for the widgets/tools for Fly View
Item {
    id: _root

    /// The strip of tiles in the bottom left corner, or the button that shows it, in this layer's coordinates.
    property rect   tileStripRect:          Qt.rect(0, height, 0, 0)
    property var    occluders:              _occluders
    property var    mapControl
    /// Width of one tile.
    property real   tileWidth:              0
    /// The Fly View's camera strip, which has the top right corner, in this layer's coordinates.
    property rect   cameraStripRect:        Qt.rect(width, 0, 0, 0)
    /// The camera controls at the right edge, in this layer's coordinates.
    property rect   cameraControlsRect:     Qt.rect(width, 0, 0, 0)

    readonly property bool multiVehiclePanelInUse: topRightPanel.inUse
    /// Space above the camera controls: the camera strip and the terrain progress
    readonly property real cameraControlsTopMargin: _cameraStripBottom + (terrainProgressHolder.height > 0 ? terrainProgressHolder.height + _toolsMargin : 0)
    /// Space below the camera controls: the bottom right widgets and the right virtual joystick
    readonly property real cameraControlsBottomMargin: Math.max(bottomRightRowLayout.height, height - _occluders.virtualJoystickRight.y) + _toolsMargin
    /// Space below the tiles: none beside the bottom right widgets, which they go above where not one tile fits there
    readonly property real tileStripBottomMargin: _tilesFitBesideBottomRight ? 0 : bottomRightRowLayout.height + _toolsMargin
    /// Space right of the tiles: the bottom right widgets
    readonly property real tileStripRightMargin: _tilesFitBesideBottomRight && bottomRightRowLayout.width > 0 ? bottomRightRowLayout.width + _toolsMargin : 0
    readonly property bool _tilesFitBesideBottomRight: width - bottomRightRowLayout.width - _toolsMargin >= tileWidth

    property var    _activeVehicle:         QGroundControl.multiVehicleManager.activeVehicle
    property var    _planMasterController:  globals.planMasterControllerFlyView
    property var    _missionController:     _planMasterController.missionController
    property var    _geoFenceController:    _planMasterController.geoFenceController
    property var    _rallyPointController:  _planMasterController.rallyPointController
    property var    _guidedController:      globals.guidedControllerFlyView
    property real   _margins:               ScreenTools.defaultFontPixelWidth / 2
    property real   _toolsMargin:           ScreenTools.defaultFontPixelWidth * 0.75
    property real   _rightPanelWidth:       ScreenTools.defaultFontPixelWidth * 30
    property real   _layoutSpacing:         ScreenTools.defaultFontPixelWidth
    property bool   _showSingleVehicleUI:   true

    /// Width of the widgets in the top right corner.
    readonly property real topRightWidth:   topRightPanel.inUse ? topRightPanel.width : terrainProgressHolder.width

    /// Where the widgets below the camera strip start
    readonly property real _cameraStripBottom: cameraStripRect.height > 0 ? cameraStripRect.y + cameraStripRect.height + _toolsMargin : 0

    /// The tool strip in this layer's coordinates, also while this layer is hidden
    readonly property rect toolStripRect: Qt.rect(toolStrip.x, toolStrip.y, toolStrip.width, toolStrip.height)

    /// Where the space beside the tool strip starts: below the map controls, also while they or this layer are hidden
    readonly property real mapControlsBottom: mapScaleRow.y + geoMapControls.buttonSize + _toolsMargin

    /// Width of the widgets in the top left corner that stay while the video has the full view.
    readonly property real topLeftWidth: toolStrip.visible ? toolStrip.x + toolStrip.width : 0

    /// Height that the tiles cover at the bottom
    readonly property real _tileStripHeight: tileStripRect.height > 0 ? height - tileStripRect.y : 0

    function _uniteRects(a, b) {
        if (a.width <= 0 || a.height <= 0) {
            return b
        }
        if (b.width <= 0 || b.height <= 0) {
            return a
        }
        const left = Math.min(a.x, b.x)
        const top = Math.min(a.y, b.y)
        return Qt.rect(left, top, Math.max(a.x + a.width, b.x + b.width) - left, Math.max(a.y + a.height, b.y + b.height) - top)
    }

    FlyViewOccluders {
        id:         _occluders
        tileStrip:  tileStripRect
        toolStrip:  toolStrip.visible ? Qt.rect(toolStrip.x, toolStrip.y, toolStrip.width, toolStrip.height) : Qt.rect(0, 0, 0, 0)
        mapScale:   mapScaleRow.coversMap ? Qt.rect(mapScaleRow.x, mapScaleRow.y, mapScaleRow.width, mapScaleRow.height) : Qt.rect(mapScaleRow.x, mapScaleRow.y, 0, 0)
        topRight: {
            const widget = topRightPanel.visible ? topRightPanel : terrainProgressHolder
            const rect = _root._uniteRects(_root.cameraStripRect, Qt.rect(widget.x, widget.y, widget.width, widget.height))
            return rect.width > 0 && rect.height > 0 ? rect : Qt.rect(_root.width, 0, 0, 0)
        }
        cameraControls: _root.cameraControlsRect
        bottomRight: {
            const row = bottomRightRowLayout
            return row.visible && row.width > 0 && row.height > 0 ? Qt.rect(row.x, row.y, row.width, row.height) : Qt.rect(_root.width, _root.height, 0, 0)
        }
        // The loader spans the full width but only the stick pads at each end cover the map
        virtualJoystickLeft: {
            const vj = virtualJoystickMultiTouch
            return vj.visible ? Qt.rect(vj.x, vj.y, vj.height, vj.height) : Qt.rect(0, _root.height, 0, 0)
        }
        virtualJoystickRight: {
            const vj = virtualJoystickMultiTouch
            return vj.visible ? Qt.rect(vj.x + vj.width - vj.height, vj.y, vj.height, vj.height) : Qt.rect(_root.width, _root.height, 0, 0)
        }
    }

    FlyViewTopRightPanel {
        id:                     topRightPanel
        objectName:             "flyViewTopRightPanel"
        anchors.top:            parent.top
        anchors.topMargin:      _cameraStripBottom
        anchors.right:          parent.right
        maximumHeight:          parent.height - _cameraStripBottom - (Math.max(bottomRightRowLayout.height, _reachedByTiles ? _tileStripHeight : 0) + _margins * 4)

        readonly property bool _reachedByTiles: tileStripRect.x + tileStripRect.width > parent.width - width
    }

    // Between the camera strip and the camera controls. Its size follows TerrainProgress, which shows and hides itself.
    Item {
        id:                 terrainProgressHolder
        anchors.top:        parent.top
        anchors.topMargin:  _cameraStripBottom
        anchors.right:      parent.right
        width:              terrainProgress.visible ? terrainProgress.implicitWidth : 0
        height:             terrainProgress.visible ? terrainProgress.implicitHeight : 0
        visible:            !topRightPanel.visible

        TerrainProgress {
            id:             terrainProgress
            anchors.fill:   parent
        }
    }

    FlyViewBottomRightRowLayout {
        id:                 bottomRightRowLayout
        objectName:         "flyViewBottomRightRowLayout"
        anchors.bottom:     parent.bottom
        anchors.right:      parent.right
        spacing:            _layoutSpacing
    }

    FlyViewMissionCompleteDialog {
        missionController:      _missionController
        geoFenceController:     _geoFenceController
        rallyPointController:   _rallyPointController
    }

    // Prevent the map's PinchHandler from stealing touch grabs from the joystick pads (issue #13450)
    Binding {
        target:   mapControl
        property: "pinchZoomDisabledByVirtualJoysticks"
        value:    virtualJoystickMultiTouch.visible && virtualJoystickMultiTouch.item && virtualJoystickMultiTouch.item.stickActive
    }

    //-- Virtual Joystick
    Loader {
        id:                         virtualJoystickMultiTouch
        z:                          QGroundControl.zOrderTopMost + 1
        anchors.right:              parent.right
        anchors.rightMargin:        anchors.leftMargin
        height:                     Math.min(parent.height * 0.25, ScreenTools.defaultFontPixelWidth * 16)
        visible:                    _virtualJoystickEnabled && !QGroundControl.videoManager.fullScreen && !(_activeVehicle ? _activeVehicle.usingHighLatencyLink : false)
        anchors.bottom:             parent.bottom
        anchors.bottomMargin:       bottomLoaderMargin
        anchors.left:               parent.left
        anchors.leftMargin:         ( y > toolStrip.y + toolStrip.height ? toolStrip.width / 2 : toolStrip.width * 1.05 + toolStrip.x)
        source:                     "qrc:/qml/QGroundControl/FlyView/VirtualJoystick.qml"
        active:                     _virtualJoystickEnabled && !(_activeVehicle ? _activeVehicle.usingHighLatencyLink : false)

        property bool autoCenterThrottle:      QGroundControl.settingsManager.appSettings.virtualJoystickAutoCenterThrottle.rawValue
        property bool leftHandedMode:          QGroundControl.settingsManager.appSettings.virtualJoystickLeftHandedMode.rawValue
        property bool _virtualJoystickEnabled: QGroundControl.settingsManager.appSettings.virtualJoystick.rawValue
        property real bottomLoaderMargin:      Math.min(parent.height / 2, Math.max(bottomRightRowLayout.height, _root._tileStripHeight) + ScreenTools.defaultFontPixelHeight * 1.5)

        property real rootWidth:            _root.width
        property var  itemX:                virtualJoystickMultiTouch.x   // real X on screen

        onRootWidthChanged: virtualJoystickMultiTouch.status == Loader.Ready && visible ? virtualJoystickMultiTouch.item.uiTotalWidth = rootWidth : undefined
        onItemXChanged:     virtualJoystickMultiTouch.status == Loader.Ready && visible ? virtualJoystickMultiTouch.item.uiRealX = itemX : undefined

        //Loader status logic
        onLoaded: {
            if (virtualJoystickMultiTouch.visible) {
                virtualJoystickMultiTouch.item.calibration = true
                virtualJoystickMultiTouch.item.uiTotalWidth = rootWidth
                virtualJoystickMultiTouch.item.uiRealX = itemX
            } else {
                virtualJoystickMultiTouch.item.calibration = false
            }
        }
    }

    FlyViewToolStrip {
        id:                     toolStrip
        objectName:             "flyViewToolStrip"
        anchors.left:           parent.left
        anchors.top:            parent.top
        z:                      QGroundControl.zOrderWidgets
        maxHeight:              tileStripRect.y - y - _toolsMargin
        visible:                !QGroundControl.videoManager.fullScreen
    }

    VehicleWarnings {
        anchors.centerIn:   parent
        z:                  QGroundControl.zOrderTopMost
    }

    Row {
        id:                 mapScaleRow
        anchors.left:       toolStrip.right
        anchors.leftMargin: _toolsMargin
        anchors.top:        parent.top
        // Below the camera strip, where that reaches over the row
        anchors.topMargin:  cameraStripRect.x < x + width + _toolsMargin ? _cameraStripBottom : 0
        spacing:            _toolsMargin

        // MapScale auto-hides by fading opacity, not visibility
        property bool coversMap: geoMapControls.visible || (mapScale.visible && mapScale.opacity > 0)

        // Google Earth-style camera controls, GeoMap engine only
        GeoMapControls {
            id:      geoMapControls
            geoMap:  mapControl && mapControl.geoMap ? mapControl.geoMap : null
            visible: !!geoMap && !ScreenTools.isTinyScreen && !mapControl.compact
        }

        QGCButton {
            objectName:             "fitRtkBaseButton"
            anchors.verticalCenter: parent.verticalCenter
            readonly property int pointCount: geoMapControls.geoMap?.rtkFitCoordinates?.length ?? 0
            visible:                geoMapControls.visible && pointCount > 0
            text:                   pointCount === 1 ? qsTr("Center Base") : qsTr("Fit RTK")
            onClicked:              _root.mapControl.fitRtkBase()
        }

        MapScale {
            id:                     mapScale
            anchors.verticalCenter: parent.verticalCenter
            mapControl:             _mapControl
            autoHide:               true
            // geoMap check: scale is ill-defined under the GeoMap engine's 3D
            // tilt; isTopDown keeps it hidden until the 3D->2D tilt animation lands
            visible:                !ScreenTools.isTinyScreen && QGroundControl.corePlugin.options.flyView.showMapScale && mapControl && !mapControl.compact &&
                                    (!mapControl.geoMap || (mapControl.geoMap.camera.mode === GeoMapCamera.Mode2D && mapControl.geoMap.camera.isTopDown))
        }
    }
}
