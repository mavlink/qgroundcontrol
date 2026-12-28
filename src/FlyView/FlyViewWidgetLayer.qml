import QtQuick
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.FlightMap
import QGroundControl.GeoMap
import QGroundControl.Viewer3D

// This is the ui overlay layer for the widgets/tools for Fly View
Item {
    id: _root

    property rect   pipViewRect:            Qt.rect(0, height, 0, 0)
    property var    occluders:              _occluders
    property var    mapControl
    property var    viewer3DCameraController
    /// The Fly View's camera strip, which lies above the instrument values, in this layer's coordinates.
    property rect   cameraStripRect:        Qt.rect(width, height, 0, 0)
    /// The strip's height while it has no message that wraps, which would depend on the width the strip gets
    property real   cameraStripHeight:      0
    /// The camera controls in the top right corner, in this layer's coordinates.
    property rect   cameraControlsRect:     Qt.rect(width, 0, 0, 0)

    readonly property bool multiVehiclePanelInUse: topRightPanel.inUse
    /// Where the camera controls start: below the terrain progress, which is above them
    readonly property real cameraControlsTopMargin: terrainProgressHolder.height > 0 ? terrainProgressHolder.height + _toolsMargin : 0
    /// Space below the camera strip: the instrument values
    readonly property real cameraStripBottomMargin: bottomRightRowLayout.valuesHeight > 0 ? bottomRightRowLayout.valuesHeight + _toolsMargin : 0
    /// Space right of the camera strip: the instrument panel
    readonly property real cameraStripRightMargin: bottomRightRowLayout.valuesRightInset > 0 ? bottomRightRowLayout.valuesRightInset + _toolsMargin : 0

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

    /// Width of the widgets in the top right corner. Unlike their occluder, it stays while full screen video hides them.
    readonly property real topRightWidth:   topRightPanel.inUse ? topRightPanel.width : Math.max(cameraControlsRect.width, terrainProgressHolder.width)

    /// Width of the widgets in the top left corner that stay while the video has the full view.
    readonly property real topLeftWidth: toolStrip.visible ? toolStrip.x + toolStrip.width : 0

    /// Width at the left that the camera strip stays clear of: the tool strip and the picture-in-picture, each where it is level with the strip
    readonly property real cameraStripLeftInset: {
        const stripBottom = height - cameraStripBottomMargin
        const toolStripIsBeside = toolStrip.y + toolStrip.height > stripBottom - cameraStripHeight
        const pipIsBeside = pipViewRect.width > 0 && pipViewRect.y < stripBottom
        return Math.max(toolStripIsBeside ? topLeftWidth : 0, pipIsBeside ? pipViewRect.x + pipViewRect.width : 0)
    }
    /// Height that the bottom right widgets and the camera strip cover. Also without the strip, so that the virtual
    /// joysticks don't move under the pilot's thumbs as it comes and goes
    readonly property real _bottomRightHeight: Math.max(bottomRightRowLayout.height, cameraStripBottomMargin + cameraStripHeight)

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
        pipView:    pipViewRect
        toolStrip:  toolStrip.visible ? Qt.rect(toolStrip.x, toolStrip.y, toolStrip.width, toolStrip.height) : Qt.rect(0, 0, 0, 0)
        mapScale:   mapScaleRow.coversMap ? Qt.rect(mapScaleRow.x, mapScaleRow.y, mapScaleRow.width, mapScaleRow.height) : Qt.rect(mapScaleRow.x, mapScaleRow.y, 0, 0)
        topRight: {
            if (topRightPanel.visible) {
                return Qt.rect(topRightPanel.x, topRightPanel.y, topRightPanel.width, topRightPanel.height)
            }
            const terrain = terrainProgressHolder
            const rect = _root._uniteRects(_root.cameraControlsRect, Qt.rect(terrain.x, terrain.y, terrain.width, terrain.height))
            return rect.width > 0 && rect.height > 0 ? rect : Qt.rect(_root.width, 0, 0, 0)
        }
        bottomRight: {
            const row = bottomRightRowLayout
            const rect = _root._uniteRects(_root.cameraStripRect, row.visible ? Qt.rect(row.x, row.y, row.width, row.height) : Qt.rect(0, 0, 0, 0))
            return rect.width > 0 && rect.height > 0 ? rect : Qt.rect(_root.width, _root.height, 0, 0)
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
        anchors.top:            parent.top
        anchors.right:          parent.right
        maximumHeight:          parent.height - (_bottomRightHeight + _margins * 4)
    }

    // Above the camera controls. Its size follows TerrainProgress, which shows and hides itself.
    Item {
        id:                 terrainProgressHolder
        anchors.top:        parent.top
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
        property var  _pipViewMargin:          Math.max(pipViewRect.height > 0 ? _root.height - pipViewRect.y + ScreenTools.defaultFontPixelHeight * 2 : 0,
                                                        _root._bottomRightHeight + ScreenTools.defaultFontPixelHeight * 1.5)

        property var  bottomLoaderMargin:      _pipViewMargin >= parent.height / 2 ? parent.height / 2 : _pipViewMargin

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
        maxHeight:              pipViewRect.y - y - _toolsMargin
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
        spacing:            _toolsMargin

        // MapScale auto-hides by fading opacity, not visibility
        property bool coversMap: geoMapControls.visible || (mapScale.visible && mapScale.opacity > 0)

        // Google Earth-style camera controls, GeoMap engine only
        GeoMapControls {
            id:      geoMapControls
            geoMap:  mapControl && mapControl.geoMap ? mapControl.geoMap : null
            visible: !!geoMap && !ScreenTools.isTinyScreen && QGCViewer3DManager.displayMode !== QGCViewer3DManager.View3D && mapControl.pipState.state === mapControl.pipState.fullState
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
            visible:                !ScreenTools.isTinyScreen && QGroundControl.corePlugin.options.flyView.showMapScale && QGCViewer3DManager.displayMode !== QGCViewer3DManager.View3D && mapControl && mapControl.pipState.state === mapControl.pipState.fullState &&
                                    (!mapControl.geoMap || (mapControl.geoMap.camera.mode === GeoMapCamera.Mode2D && mapControl.geoMap.camera.isTopDown))
        }
    }

    Viewer3DScaleBar {
        objectName:         "viewer3DScaleBar"
        anchors.left:       toolStrip.right
        anchors.leftMargin: _toolsMargin
        anchors.top:        parent.top
        controller:         _root.viewer3DCameraController
        autoHide:           true
        visible:            !ScreenTools.isTinyScreen && QGroundControl.corePlugin.options.flyView.showMapScale && QGCViewer3DManager.displayMode === QGCViewer3DManager.View3D && !!_root.viewer3DCameraController
    }
}
