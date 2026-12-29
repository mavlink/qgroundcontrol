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

    readonly property bool _videoIsMain: !tiles.mapIsMain
    readonly property bool _fullScreen: QGroundControl.videoManager.fullScreen

    // Whether the photo/video controls and the camera strip are shown. In full screen they are hidden until the user
    // shows them there, which is not remembered. Without photo/video controls there is no tab to show the strip again.
    readonly property string _cameraControlsShownSettingsKey: "FlyViewCameraControlsShown"
    property bool _cameraControlsShown: QGroundControl.loadBoolGlobalSetting(_cameraControlsShownSettingsKey, true)
    property bool _cameraControlsShownInFullScreen: false
    readonly property bool _cameraControlsAvailable: cameraControls.available && !widgetLayer.multiVehiclePanelInUse
    readonly property bool _cameraWidgetsShown: _fullScreen ? _cameraControlsShownInFullScreen && _cameraControlsAvailable
                                                            : _cameraControlsShown || !_cameraControlsAvailable

    on_FullScreenChanged: _cameraControlsShownInFullScreen = false

    function _toggleCameraControls() {
        if (_fullScreen) {
            _cameraControlsShownInFullScreen = !_cameraControlsShownInFullScreen
        } else {
            _cameraControlsShown = !_cameraControlsShown
            QGroundControl.saveBoolGlobalSetting(_cameraControlsShownSettingsKey, _cameraControlsShown)
        }
    }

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
                chromeBottomMargin:     mapHolder.height - widgetLayer.y - Math.min(_layerOccluders.tileStrip.y, _layerOccluders.virtualJoystickLeft.y) + ScreenTools.defaultFontPixelWidth / 2
                mapName:                "FlightDisplayView"
            }
        }

        FlyViewVideo {
            id:         videoControl
            anchors.fill: parent
            shown:      _videoIsMain
        }

        // Over the map or the video, whose presses it takes
        FlyViewTiles {
            id:                     tiles
            objectName:             "flyViewTiles"
            anchors.left:           widgetLayer.left
            anchors.bottom:         parent.bottom
            anchors.bottomMargin:   ScreenTools.edgeMargin + widgetLayer.tileStripBottomMargin
            z:                      QGroundControl.zOrderWidgets
            viewWidth:              parent.width
            viewHeight:             parent.height
            maximumWidth:           widgetLayer.width - widgetLayer.tileStripRightMargin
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
            visible:                !_fullScreen
        }

        // Outside the widget layer, which full screen hides: the user can show the camera controls there.
        // The multi-vehicle panel has the camera controls: with that panel the strip has only the state of the video and
        // the gimbal.
        // Over the video, but under the widget layer, whose tool strip a wide strip must not cover.
        FlyViewCameraStrip {
            id:                     cameraStrip
            objectName:             "flyViewCameraStrip"
            anchors.top:            parent.top
            anchors.topMargin:      _fullScreen ? ScreenTools.edgeMargin : widgetLayer.y
            anchors.right:          widgetLayer.right
            z:                      _fullItemZorder + 1.5
            maximumWidth:           widgetLayer.width - widgetLayer.topLeftWidth - _widgetMargin
            messagesOnly:           !_cameraWidgetsShown
            showCameraInfo:         !widgetLayer.multiVehiclePanelInUse
            showZoom:               !widgetLayer.multiVehiclePanelInUse && _videoIsMain
            // Without a video to choose a target on, only to end the tracking
            showTrackingButton:     !widgetLayer.multiVehiclePanelInUse && (showTrackingMessages || cameraStrip.trackingOn)
            showTrackingMessages:   _videoIsMain && videoControl.canChooseTarget
        }

        // At the top of the picture, below the toolbar and any bar over the picture, and beside the camera strip or else below it
        FlyViewCompassStrip {
            id:                         compassStrip
            objectName:                 "flyViewCompassStrip"
            anchors.horizontalCenter:   parent.horizontalCenter
            y:                          _fits ? _pictureTop : Math.max(_pictureTop, _cornerBottom)
            z:                          cameraStrip.z
            width:                      Math.min(preferredWidth, _fits ? _availableWidth : _fullWidth,
                                                 Math.max(minimumWidth, videoControl.videoWidth - (ScreenTools.edgeMargin * 2)))
            visible:                    _videoIsMain && available && _fullWidth >= minimumWidth
                                        && QGroundControl.settingsManager.videoSettings.showCompassStrip.rawValue

            readonly property real _areaTop:        _fullScreen ? ScreenTools.edgeMargin : widgetLayer.y
            readonly property real _pictureTop:     Math.max(_areaTop, ((parent.height - videoControl.videoHeight) / 2) + ScreenTools.edgeMargin)
            // At the left the tool strip and its tab, at the right the multi-vehicle panel or the terrain progress
            readonly property real _sideWidth:      Math.max(toolStripToggle.x + toolStripToggle.width, _fullScreen ? 0 : ScreenTools.edgeMargin + widgetLayer.topRightWidth)
            readonly property real _fullWidth:      parent.width - (2 * (_sideWidth + _widgetMargin))
            // The camera strip has the top right corner, while it is shown
            readonly property real _cornerWidth:    parent.width - cameraStrip.x
            readonly property real _cornerBottom:   cameraStrip.visible ? cameraStrip.y + cameraStrip.height + _widgetMargin : 0
            readonly property real _availableWidth: _pictureTop >= _cornerBottom ? _fullWidth : Math.min(_fullWidth, parent.width - (2 * (_cornerWidth + _widgetMargin)))
            readonly property bool _fits:           _availableWidth >= minimumWidth
        }

        // Outside the widget layer as well, for the user to show in full screen
        FlyViewTopRightColumnLayout {
            id: cameraControls
            objectName: "flyViewCameraControls"
            anchors.right: widgetLayer.right
            // Centered between the toolbar and the bottom edge, or as near to that as the widgets above and below allow
            y: {
                const fullScreen = _fullScreen
                const areaTop = fullScreen ? ScreenTools.edgeMargin : widgetLayer.y
                const areaBottom = parent.height - ScreenTools.edgeMargin
                const stripHeight = cameraStrip.visible ? cameraStrip.height + _widgetMargin : 0
                const minimumY = areaTop + (fullScreen ? stripHeight : widgetLayer.cameraControlsTopMargin)
                const tilesHeight = tiles.visible && tiles.x + tiles.width > x - cameraControlsToggle.width ? areaBottom - tiles.y + _widgetMargin : 0
                const maximumY = areaBottom - Math.max(fullScreen ? 0 : widgetLayer.cameraControlsBottomMargin, tilesHeight) - height
                return Math.round(Math.max(minimumY, Math.min((areaTop + areaBottom - height) / 2, maximumY)))
            }
            z: cameraStrip.z
            visible: _cameraWidgetsShown && !widgetLayer.multiVehiclePanelInUse
        }

        PanelToggleTab {
            id: cameraControlsToggle
            objectName: "flyViewCameraControlsToggle"
            x: cameraControls.visible ? cameraControls.x - width : widgetLayer.x + widgetLayer.width + ScreenTools.edgeMargin - width
            y: cameraControls.y + ((cameraControls.height - height) / 2)
            z: cameraStrip.z
            expanded: _cameraWidgetsShown
            fading: true
            visible: _cameraControlsAvailable
            onClicked: {
                doubleClickTimer.restart()
                _toggleCameraControls()
            }
        }

        // The way out of full screen as well, so it is outside the widget layer. Under that, for the tool strip's drop panel
        // to cover it.
        PanelToggleTab {
            id: toolStripToggle
            objectName: "flyViewToolStripToggle"
            x: _fullScreen ? 0 : widgetLayer.x + widgetLayer.toolStripRect.x + widgetLayer.toolStripRect.width
            y: widgetLayer.y + Math.max(widgetLayer.mapControlsBottom, widgetLayer.toolStripRect.y + ((widgetLayer.toolStripRect.height - height) / 2))
            z: cameraStrip.z
            panelOnLeft: true
            expanded: !_fullScreen
            fading: true
            onClicked: {
                doubleClickTimer.restart()
                QGroundControl.videoManager.fullScreen = !QGroundControl.videoManager.fullScreen
            }
        }

        FlyViewCustomLayer {
            id:                 customOverlay
            anchors.fill:       widgetLayer
            z:                  _fullItemZorder + 2
            occluders:          _layerOccluders
            mapControl:         _mapControl
            visible:            !_fullScreen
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
            objectName:         "guidedActionsController"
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
        visible:            !_fullScreen
    }

    // The tabs that hide the widgets move when clicked. This takes the second click of a double-click, which would otherwise
    // reach what is there now, as the video, which would toggle full screen.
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
