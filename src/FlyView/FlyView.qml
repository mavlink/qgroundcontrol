import QtQuick
import QtQuick.Controls
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.Toolbar

Item {
    id: _root

    // These should only be used by MainRootWindow
    property var planController:    _planController
    property var guidedController:  _guidedController

    PlanMasterController {
        id:                     _planController
        flyView:                true
        Component.onCompleted:  start()
    }

    property var    _activeVehicle:         QGroundControl.multiVehicleManager.activeVehicle
    property var    _missionController:     _planController.missionController
    property var    _geoFenceController:    _planController.geoFenceController
    property var    _rallyPointController:  _planController.rallyPointController
    property real   _margins:               ScreenTools.defaultFontPixelWidth / 2
    property var    _guidedController:      guidedActionsController
    property var    _guidedValueSlider:     guidedValueSlider
    property var    _widgetLayer:           widgetLayer
    property real   _rightPanelWidth:       ScreenTools.defaultFontPixelWidth * 30
    property var    _mapControl:            mapEngineLoader.item
    property real   _widgetMargin:          ScreenTools.defaultFontPixelWidth * 0.75
    property var    _layerOccluders:        widgetLayer.occluders
    property var    _mapOccluders:          _layerOccluders.all.concat(customOverlay.customOccluders).map(r => Qt.rect(r.x + widgetLayer.x, r.y + widgetLayer.y, r.width, r.height))
    // Margins which keep what the map shows in its bottom left corner clear of the tool strip, and of the tile strip and the virtual joystick
    property real   _mapCornerLeftMargin:   widgetLayer.x + _layerOccluders.toolStrip.x + _layerOccluders.toolStrip.width + _widgetMargin
    property real   _mapCornerBottomMargin: mapHolder.height - widgetLayer.y - Math.min(_layerOccluders.tileStrip.y, _layerOccluders.virtualJoystickLeft.y) + ScreenTools.defaultFontPixelWidth / 2

    readonly property bool _videoIsMain: !tiles.mapIsMain

    // The prompt is about the vehicle that refused the command
    on_ActiveVehicleChanged: {
        if (gimbalControlConnections.prompt) {
            gimbalControlConnections.prompt.close()
        }
    }

    property real   _fullItemZorder:    0

    function dropMainStatusIndicatorTool(showMessages = false) {
        toolbar.dropMainStatusIndicatorTool(showMessages);
    }

    Item {
        id:                 mapHolder
        anchors.fill:       parent

        // The loaded item is placed by the binding of its parent, not the Loader.
        Loader {
            id: mapEngineLoader
            Component.onCompleted: sourceComponent = geoMapEngineComponent
        }

        Component {
            id: geoMapEngineComponent

            FlyViewMapAdapter {
                objectName:             "flyViewMapAdapter"
                planMasterController:   _planController
                rightPanelWidth:        ScreenTools.defaultFontPixelHeight * 9
                anchors.fill:           parent
                compact:                _videoIsMain
                viewportRect:           Qt.rect(widgetLayer.x, widgetLayer.y, widgetLayer.width, widgetLayer.height)
                occluders:              _mapOccluders
                chromeTopMargin:        widgetLayer.y + _layerOccluders.topRight.y + _layerOccluders.topRight.height + _widgetMargin
                chromeBottomMargin:     _mapCornerBottomMargin
                attributionLeftMargin:  _mapCornerLeftMargin
                mapName:                "FlightDisplayView"
            }
        }

        FlyViewVideo {
            id:         videoControl
            anchors.fill: parent
            shown:      _videoIsMain
            // The toolbar's own margin is the gap below it. The camera strip has the corner before the button.
            topInset:   (QGroundControl.videoManager.fullScreen ? 0 : toolbar.height - ScreenTools.edgeMargin) + (cameraStrip.visible ? cameraStrip.height + _widgetMargin : 0)
            showFullScreenButton: widgetLayer.multiVehiclePanelInUse
            onFullScreenToggled: doubleClickTimer.restart()

            // Full screen hides the widgets there
            rightInset: QGroundControl.videoManager.fullScreen
                        ? 0 : mapHolder.width - (widgetLayer.x + widgetLayer.width) - ScreenTools.edgeMargin +
                              (widgetLayer.topRightWidth > 0 ? widgetLayer.topRightWidth + _widgetMargin : 0)
        }

        // Outside the widget layer, which full screen video hides, and over the map or the video, whose presses it takes
        FlyViewTiles {
            id:                     tiles
            objectName:             "flyViewTiles"
            anchors.left:           widgetLayer.left
            anchors.bottom:         parent.bottom
            anchors.bottomMargin:   ScreenTools.edgeMargin + (QGroundControl.videoManager.fullScreen ? 0 : widgetLayer.tileStripBottomMargin)
            z:                      QGroundControl.zOrderWidgets
            viewWidth:              parent.width
            viewHeight:             parent.height
            maximumWidth:           widgetLayer.width - (QGroundControl.videoManager.fullScreen ? 0 : widgetLayer.tileStripRightMargin)
        }

        Binding {
            target:     mapEngineLoader.item
            property:   "parent"
            value:      tiles.mapTarget ? tiles.mapTarget : mapHolder
        }

        FlyViewWidgetLayer {
            id:                     widgetLayer
            objectName:             "flyViewWidgetLayer"
            anchors.top:            parent.top
            anchors.bottom:         parent.bottom
            anchors.left:           parent.left
            anchors.right:          guidedValueSlider.visible ? guidedValueSlider.left : parent.right
            anchors.margins:        ScreenTools.edgeMargin
            anchors.topMargin:      toolbar.height
            z:                      _fullItemZorder + 2
            tileStripRect:          tiles.visible ? Qt.rect(tiles.x - x, tiles.y - y, tiles.width, tiles.height) : Qt.rect(0, height, 0, 0)
            tileWidth:              tiles.tileWidth
            mapControl:             _mapControl
            cameraStripRect:        cameraStrip.visible ? Qt.rect(cameraStrip.x - x, cameraStrip.y - y, cameraStrip.width, cameraStrip.height) : Qt.rect(width, 0, 0, 0)
            cameraControlsRect:     cameraControls.visible ? Qt.rect(cameraControls.x - x, cameraControls.y - y, cameraControls.width, cameraControls.childrenRect.height) : Qt.rect(width, 0, 0, 0)
            visible:                !QGroundControl.videoManager.fullScreen
        }

        // Outside the widget layer, which full screen video hides: its full screen button is how to leave full screen.
        // The multi-vehicle panel has the camera controls, and the video keeps its own button: with that panel the
        // strip has only the state of the video and the gimbal.
        // Over the video, but under the widget layer, whose tool strip a wide strip must not cover.
        FlyViewCameraStrip {
            id:                     cameraStrip
            objectName:             "flyViewCameraStrip"
            anchors.top:            parent.top
            anchors.topMargin:      QGroundControl.videoManager.fullScreen ? ScreenTools.edgeMargin : widgetLayer.y
            anchors.right:          widgetLayer.right
            z:                      _fullItemZorder + 1.5
            maximumWidth:           widgetLayer.width - widgetLayer.topLeftWidth - _widgetMargin
            showInfo:               !QGroundControl.videoManager.fullScreen
            showCameraInfo:         !widgetLayer.multiVehiclePanelInUse
            showFullScreenButton:   !widgetLayer.multiVehiclePanelInUse && _videoIsMain
            showZoom:               !widgetLayer.multiVehiclePanelInUse && _videoIsMain
            // Without a video to choose a target on, only to end the tracking
            showTrackingButton:     !widgetLayer.multiVehiclePanelInUse && (showTrackingMessages || cameraStrip.trackingOn)
            showTrackingMessages:   _videoIsMain && videoControl.canChooseTarget
            onFullScreenToggled:    doubleClickTimer.restart()
        }

        // Outside the widget layer as well, so that full screen video keeps the capture buttons
        FlyViewTopRightColumnLayout {
            id: cameraControls
            objectName: "flyViewCameraControls"
            anchors.right: widgetLayer.right
            // Centered between the toolbar and the bottom edge, or as near to that as the widgets above and below allow
            y: {
                const fullScreen = QGroundControl.videoManager.fullScreen
                const areaTop = fullScreen ? ScreenTools.edgeMargin : widgetLayer.y
                const areaBottom = parent.height - ScreenTools.edgeMargin
                const stripHeight = cameraStrip.visible ? cameraStrip.height + _widgetMargin : 0
                const minimumY = areaTop + (fullScreen ? stripHeight : widgetLayer.cameraControlsTopMargin)
                const tilesHeight = tiles.visible && tiles.x + tiles.width > x ? areaBottom - tiles.y + _widgetMargin : 0
                const maximumY = areaBottom - Math.max(fullScreen ? 0 : widgetLayer.cameraControlsBottomMargin, tilesHeight) - height
                return Math.round(Math.max(minimumY, Math.min((areaTop + areaBottom - height) / 2, maximumY)))
            }
            z: cameraStrip.z
            visible: !widgetLayer.multiVehiclePanelInUse
        }

        FlyViewCustomLayer {
            id:                 customOverlay
            anchors.fill:       widgetLayer
            z:                  _fullItemZorder + 2
            occluders:          _layerOccluders
            mapControl:         _mapControl
            visible:            !QGroundControl.videoManager.fullScreen
        }

        // Development tool for visualizing the occluders, show if needed
        FlyViewOccluderViewer {
            id:                     occluderViewer
            anchors.fill:           widgetLayer
            z:                      widgetLayer.z + 1
            occluders:              _layerOccluders
            customOccluders:        customOverlay.customOccluders
            visible:                false
        }

        GuidedActionsController {
            id:                 guidedActionsController
            missionController:  _missionController
            guidedValueSlider:     _guidedValueSlider
        }

        //-- Guided value slider (e.g. altitude)
        GuidedValueSlider {
            id:                 guidedValueSlider
            objectName:         "guidedValueSlider"
            anchors.right:      parent.right
            anchors.top:        parent.top
            anchors.bottom:     parent.bottom
            anchors.margins:    ScreenTools.edgeMargin
            anchors.topMargin:  toolbar.height
            z:                  QGroundControl.zOrderTopMost
            visible:            false
        }
    }

    FlyViewToolBar {
        id:                 toolbar
        guidedValueSlider:  _guidedValueSlider
        visible:            !QGroundControl.videoManager.fullScreen
    }

    // The full screen button moves when clicked. This takes the second click of a double-click, which would otherwise
    // reach what is there now: the video, which would toggle back, or the instrument values.
    MouseArea {
        objectName:     "flyViewDoubleClickGuard"
        anchors.fill:   parent
        z:              QGroundControl.zOrderTopMost
        visible:        doubleClickTimer.running

        Timer {
            id:         doubleClickTimer
            interval:   Qt.styleHints.mouseDoubleClickInterval
        }
    }

    // Any gimbal command can be refused, whether it comes from the camera panel, the video or a joystick
    Connections {
        id:     gimbalControlConnections
        target: _activeVehicle ? _activeVehicle.gimbalController : null

        property var prompt: null

        function onShowAcquireGimbalControlPopup() {
            if (!prompt) {
                prompt = gimbalControlPromptFactory.open()
            }
        }
    }

    QGCPopupDialogFactory {
        id: gimbalControlPromptFactory
        dialogComponent: gimbalControlPromptComponent
    }

    Component {
        id: gimbalControlPromptComponent

        QGCSimpleMessageDialog {
            title: qsTr("Take Gimbal Control?")
            text: qsTr("Another user has control of the gimbal, so your command was not sent. Take control now?")
            buttons: Dialog.Yes | Dialog.No
            acceptFunction: function() {
                if (gimbalControlConnections.target) {
                    gimbalControlConnections.target.acquireGimbalControl()
                }
            }
            closeFunction: function() { gimbalControlConnections.prompt = null }
        }
    }
}
