import QtQuick
import QtQuick.Controls
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.Toolbar
import QGroundControl.Viewer3D

Item {
    id: _root

    readonly property bool _is3DMode:       QGCViewer3DManager.displayMode === QGCViewer3DManager.View3D
    readonly property bool _keepSceneAlive: QGroundControl.settingsManager.viewer3DSettings.keepSceneAlive.rawValue

    // These should only be used by MainRootWindow
    property var planController:    _planController
    property var guidedController:  _guidedController

    PlanMasterController {
        id:                     _planController
        flyView:                true
        Component.onCompleted:  start()
    }

    property bool   _mainWindowIsMap:       _mapControl ? _mapControl.pipState.state === _mapControl.pipState.fullState : true
    property bool   _isFullWindowItemDark:  _mainWindowIsMap ? (_mapControl ? _mapControl.isSatelliteMap : true) : true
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

    // The video keeps its full state when it goes away, and the map then has the full view
    readonly property bool _videoIsMain: QGroundControl.videoManager.hasVideo && videoControl.pipState.state === videoControl.pipState.fullState

    // The prompt is about the vehicle that refused the command
    on_ActiveVehicleChanged: {
        if (gimbalControlConnections.prompt) {
            gimbalControlConnections.prompt.close()
        }
    }

    property real   _fullItemZorder:    0
    property real   _pipItemZorder:     QGroundControl.zOrderWidgets

    function dropMainStatusIndicatorTool(showMessages = false) {
        toolbar.dropMainStatusIndicatorTool(showMessages);
    }

    Item {
        id:                 mapHolder
        anchors.fill:       parent

        // The loaded item is positioned/reparented by its PipState, not the Loader.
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
                pipView:                _pipView
                pipMode:                !_mainWindowIsMap
                viewportRect:           Qt.rect(widgetLayer.x, widgetLayer.y, widgetLayer.width, widgetLayer.height)
                occluders:              _mapOccluders
                chromeTopMargin:        widgetLayer.y + _layerOccluders.topRight.y + _layerOccluders.topRight.height + _widgetMargin
                chromeBottomMargin:     mapHolder.height - widgetLayer.y - Math.min(_layerOccluders.pipView.y, _layerOccluders.virtualJoystickLeft.y) + ScreenTools.defaultFontPixelWidth / 2
                mapName:                "FlightDisplayView"
                enabled:                !_is3DMode
                visible:                !_is3DMode
            }
        }

        FlyViewVideo {
            id:         videoControl
            pipView:    _pipView
            // The toolbar's own margin is the gap below it
            topInset:   QGroundControl.videoManager.fullScreen ? 0 : toolbar.height - ScreenTools.edgeMargin
            leftInset:  QGroundControl.videoManager.fullScreen ? 0 : widgetLayer.x + widgetLayer.topLeftWidth
            showFullScreenButton: widgetLayer.multiVehiclePanelInUse
            onFullScreenToggled: doubleClickTimer.restart()

            // The multi-vehicle panel, which full screen hides, leaves the corner to the video's own full screen button
            rightInset: QGroundControl.videoManager.fullScreen && widgetLayer.multiVehiclePanelInUse ? 0 : widgetsRightInset

            property real widgetsRightInset: 0

            // Held in full screen, so that the tiles stay clear of the camera controls while the widgets it hides change their size
            Binding on widgetsRightInset {
                when:           !QGroundControl.videoManager.fullScreen
                value:          mapHolder.width - (widgetLayer.x + widgetLayer.width) - ScreenTools.edgeMargin +
                                    (widgetLayer.topRightWidth > 0 ? widgetLayer.topRightWidth + _widgetMargin : 0)
                restoreMode:    Binding.RestoreNone
            }
        }

        PipView {
            id:                     _pipView
            objectName:             "flyViewPipView"
            anchors.left:           parent.left
            anchors.bottom:         parent.bottom
            anchors.margins:        ScreenTools.edgeMargin
            item1IsFullSettingsKey: "MainFlyWindowIsMap"
            item1:                  _mapControl
            item2:                  QGroundControl.videoManager.hasVideo ? videoControl : null
            show:                   QGroundControl.videoManager.hasVideo && !QGroundControl.videoManager.fullScreen &&
                                        (videoControl.pipState.state === videoControl.pipState.pipState ||
                                         (_mapControl && _mapControl.pipState.state === _mapControl.pipState.pipState))
            z:                      QGroundControl.zOrderWidgets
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
            pipViewRect:            _pipView.visible ? Qt.rect(_pipView.x + _pipView.occupiedRect.x - x, _pipView.y + _pipView.occupiedRect.y - y, _pipView.occupiedRect.width, _pipView.occupiedRect.height) : Qt.rect(0, height, 0, 0)
            mapControl:             _mapControl
            viewer3DCameraController: viewer3DLoader.item ? viewer3DLoader.item.cameraController : null
            cameraStripRect:        cameraStrip.visible ? Qt.rect(cameraStrip.x - x, cameraStrip.y - y, cameraStrip.width, cameraStrip.height) : Qt.rect(width, height, 0, 0)
            cameraStripHeight:      cameraStrip.singleLineHeight
            cameraControlsRect:     cameraControls.visible ? Qt.rect(cameraControls.x - x, cameraControls.y - y, cameraControls.width, cameraControls.childrenRect.height) : Qt.rect(width, 0, 0, 0)
            visible:                !QGroundControl.videoManager.fullScreen
        }

        // Outside the widget layer, which full screen video hides: its full screen button is how to leave full screen.
        // In full screen it takes the corner that the instruments leave.
        // The multi-vehicle panel has the camera controls, and the video keeps its own button: with that panel the
        // strip has only the state of the video and the gimbal.
        // Over the video and the 3D view, but under the widget layer, whose tool strip a wide strip must not cover.
        FlyViewCameraStrip {
            id:                     cameraStrip
            objectName:             "flyViewCameraStrip"
            anchors.bottom:         parent.bottom
            anchors.bottomMargin:   ScreenTools.edgeMargin + (QGroundControl.videoManager.fullScreen ? 0 : widgetLayer.cameraStripBottomMargin)
            anchors.right:          widgetLayer.right
            anchors.rightMargin:    QGroundControl.videoManager.fullScreen ? 0 : widgetLayer.cameraStripRightMargin
            z:                      _fullItemZorder + 1.5
            maximumWidth:           widgetLayer.width - widgetLayer.cameraStripLeftInset - _widgetMargin - anchors.rightMargin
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
            anchors.top: parent.top
            anchors.topMargin: QGroundControl.videoManager.fullScreen ? ScreenTools.edgeMargin : toolbar.height + widgetLayer.cameraControlsTopMargin
            anchors.right: widgetLayer.right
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

        Loader {
            id:           viewer3DLoader
            z:            1
            anchors.fill: parent
            visible:      _is3DMode
        }

        Connections {
            target: QGCViewer3DManager
            function onDisplayModeChanged() {
                if (QGCViewer3DManager.displayMode === QGCViewer3DManager.View3D) {
                    if (!viewer3DLoader.item) {
                        viewer3DLoader.setSource("qrc:/qml/QGroundControl/Viewer3D/Models3D/Viewer3DModel.qml")
                    }
                } else if (!_keepSceneAlive) {
                    viewer3DLoader.source = ""
                }
            }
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
