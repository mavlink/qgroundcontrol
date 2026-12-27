pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.VideoManager

/// Camera strip under the toolbar at the right edge: the state of the video, camera and gimbal as values captioned in a
/// small font, side by side, then the buttons. Hidden while it has nothing to show. Clicking it opens the camera panel,
/// at the tab of the value clicked.
Rectangle {
    id: root

    /// false: only the zoom, tracking and full screen buttons, as while the video is full screen
    property bool showInfo: true
    /// false: of the values only those of the video and the gimbal, as beside the multi-vehicle panel, which has the
    /// camera's
    property bool showCameraInfo: true
    /// The width there is for the strip: the exposure settings show only where they fit, and in the camera panel always
    property real maximumWidth: Number.POSITIVE_INFINITY
    property bool showFullScreenButton: false
    /// The zoom level and buttons of a camera that can zoom; they stay in full screen
    property bool showZoom: false
    /// The camera tracking button; it stays in full screen
    property bool showTrackingButton: false
    /// While the user is to choose the camera's target, and once it is lost, have the strip say so and show nothing
    /// else than the tracking button. Not for when there is no video of the camera to choose the target on
    property bool showTrackingMessages: false
    /// Whether the camera tracks a target, or the user is to choose one
    readonly property bool trackingOn: !!_camera && _camera.trackingState !== MavlinkCameraControlInterface.TRACKING_OFF

    readonly property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _cameraManager: _activeVehicle ? _activeVehicle.cameraManager : null
    readonly property var _camera: _cameraManager ? _cameraManager.currentCameraInstance : null
    readonly property var _gimbalController: _activeVehicle ? _activeVehicle.gimbalController : null
    readonly property var _gimbal: _gimbalController ? _gimbalController.activeGimbal : null
    // From the camera, not the items' own visible: under a hidden parent that reads false, and the strip would stay hidden
    readonly property bool _cameraStorageReady: !!_camera && _camera.storageStatus === MavlinkCameraControlInterface.STORAGE_READY
    readonly property bool _cameraBatteryReported: !!_camera && _camera.batteryRemaining >= 0
    // Each is null while the camera's definition says the setting does not apply, as ISO under auto exposure
    readonly property var _shutterSpeedFact: _camera ? _camera.shutterSpeed : null
    readonly property var _isoFact: _camera ? _camera.iso : null
    readonly property var _evFact: _camera ? _camera.ev : null
    readonly property var _apertureFact: _camera ? _camera.aperture : null
    readonly property bool _choosingTarget: !!_camera && _camera.trackingState === MavlinkCameraControlInterface.TRACKING_CHOOSING
    readonly property bool _trackingMessageShown: showTrackingMessages && (_choosingTarget || targetLostTimer.running)
    readonly property bool _infoShown: showInfo && !_trackingMessageShown
    readonly property bool _zoomShown: showZoom && !_trackingMessageShown && !!_camera && _camera.hasZoom
    readonly property bool _trackingShown: (showTrackingButton || _trackingMessageShown) && !!_camera && _camera.hasTracking
    readonly property bool _cameraInfoShown: _infoShown && showCameraInfo && !!_camera
    // Not in full screen, where the strip is only for the video shown
    readonly property bool _panelAvailable: _cameraInfoShown || (_infoShown && (videoHealth.shown || !!_gimbal))
    readonly property bool _exposureFits: videoItem.shownWidth + exposureRow.neededWidth + otherItems.implicitWidth
                                          + (itemRow.spacing * 2) + (_smallMargins * 2) <= maximumWidth
    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    readonly property real _smallMargins: ScreenTools.defaultFontPixelWidth / 2
    // As VideoFullScreenButton's
    readonly property real _buttonSize: Math.max(ScreenTools.implicitButtonHeight, ScreenTools.minTouchPixels)

    signal fullScreenToggled()

    function _openPanel(tab) {
        _panelTab = tab
        mainWindow.showIndicatorDrawer(cameraPanelComponent, root)
    }

    property int _panelTab: CameraPanel.Tab.Camera

    implicitWidth: itemRow.implicitWidth + (_smallMargins * 2)
    implicitHeight: itemRow.height + (_smallMargins * 2)
    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.5)
    radius: _margins
    visible: _panelAvailable || showFullScreenButton || _zoomShown || _trackingShown

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    VideoHealth { id: videoHealth }

    on_ChoosingTargetChanged: targetLostTimer.stop()
    on_CameraChanged: targetLostTimer.stop()

    Connections {
        target: root._camera

        function onTrackingLost() {
            targetLostTimer.restart()
        }
    }

    Timer {
        id: targetLostTimer
        interval: 3000
    }

    component InfoItem: ColumnLayout {
        id: item

        required property string caption
        required property string value
        required property string valueObjectName
        property color color: qgcPal.textPrimary
        /// The tab of the camera panel that a click opens
        property int tab: CameraPanel.Tab.Camera
        /// The item's width, also while it is hidden
        readonly property real naturalWidth: Math.max(captionLabel.implicitWidth, valueLabel.implicitWidth)

        spacing: 0

        TapHandler {
            enabled: root._panelAvailable
            gesturePolicy: TapHandler.WithinBounds
            onTapped: root._openPanel(item.tab)
        }

        QGCLabel {
            id: captionLabel
            Layout.alignment: Qt.AlignHCenter
            color: item.color
            text: item.caption
            font.pointSize: ScreenTools.smallFontPointSize
        }

        QGCLabel {
            id: valueLabel
            objectName: item.valueObjectName
            Layout.alignment: Qt.AlignHCenter
            color: item.color
            text: item.value
        }
    }

    component SettingInfoItem: InfoItem {
        required property var fact

        Layout.alignment: Qt.AlignVCenter
        value: fact ? fact.enumOrValueString : ""
        visible: !!fact
    }

    component StripIcon: Item {
        id: stripIcon

        required property url source
        /// Of the button while it is on
        property color backgroundColor: "transparent"

        implicitWidth: root._buttonSize
        implicitHeight: implicitWidth

        Rectangle {
            anchors.fill: parent
            radius: ScreenTools.defaultBorderRadius
            color: stripIcon.backgroundColor
        }

        QGCColoredImage {
            anchors.centerIn: parent
            width: parent.width * 0.6
            height: width
            sourceSize.height: height
            source: stripIcon.source
            fillMode: Image.PreserveAspectFit
            color: stripIcon.backgroundColor.a > 0 ? qgcPal.accentText : qgcPal.textPrimary
        }
    }

    // Takes every click and wheel turn, which would otherwise reach the video or map below
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: root._panelAvailable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onWheel: (wheel) => { wheel.accepted = true }
        onClicked: {
            if (root._panelAvailable) {
                root._openPanel(CameraPanel.Tab.Camera)
            }
        }
    }

    Component {
        id: cameraPanelComponent

        CameraPanel { initialTab: root._panelTab }
    }

    // Gives the strip the height of the values also while it shows none, so that the buttons don't move with them
    InfoItem {
        id: heightReference
        caption: " "
        value: " "
        valueObjectName: ""
        opacity: 0
    }

    // Anchored top right, so that the full screen button stays under the finger as the items before it come and go
    RowLayout {
        id: itemRow
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: root._smallMargins
        height: Math.max(implicitHeight, heightReference.implicitHeight)
        spacing: root._margins

        InfoItem {
            id: videoItem

            readonly property real shownWidth: root.showInfo && videoHealth.shown ? naturalWidth : 0

            Layout.alignment: Qt.AlignVCenter
            caption: videoHealth.stats.valid ? qsTr("FPS") : qsTr("Video")
            value: videoHealth.stats.valid ? videoHealth.stats.fps.toFixed(0) : videoHealth.stateText
            valueObjectName: "flyViewCameraStrip_video"
            color: videoHealth.videoManager.degraded ? qgcPal.colorOrange : qgcPal.textPrimary
            tab: CameraPanel.Tab.Video
            visible: root._infoShown && videoHealth.shown
        }

        RowLayout {
            id: exposureRow

            readonly property var _items: [shutterItem, isoItem, evItem, apertureItem].filter((item) => !!item.fact)
            /// From the values, not the implicit width: that of a hidden row is 0
            readonly property real neededWidth: _items.reduce((sum, item) => sum + item.naturalWidth, 0) + spacing * Math.max(0, _items.length - 1)

            Layout.alignment: Qt.AlignVCenter
            spacing: root._margins
            visible: root._cameraInfoShown && _items.length > 0 && root._exposureFits

            SettingInfoItem {
                id: shutterItem
                caption: qsTr("Shutter")
                fact: root._shutterSpeedFact
                valueObjectName: "flyViewCameraStrip_shutterSpeed"
            }

            SettingInfoItem {
                id: isoItem
                caption: qsTr("ISO")
                fact: root._isoFact
                valueObjectName: "flyViewCameraStrip_iso"
            }

            SettingInfoItem {
                id: evItem
                caption: qsTr("EV")
                fact: root._evFact
                valueObjectName: "flyViewCameraStrip_ev"
            }

            SettingInfoItem {
                id: apertureItem
                caption: qsTr("Aperture")
                fact: root._apertureFact
                valueObjectName: "flyViewCameraStrip_aperture"
            }
        }

        RowLayout {
            id: otherItems
            spacing: root._margins

            InfoItem {
                Layout.alignment: Qt.AlignVCenter
                caption: qsTr("Free")
                value: root._cameraStorageReady ? root._camera.storageFreeStr : ""
                valueObjectName: "flyViewCameraStrip_free"
                visible: root._cameraInfoShown && root._cameraStorageReady
            }

            InfoItem {
                Layout.alignment: Qt.AlignVCenter
                caption: qsTr("Camera Battery")
                value: root._cameraBatteryReported ? root._camera.batteryRemainingStr : ""
                valueObjectName: "flyViewCameraStrip_battery"
                visible: root._cameraInfoShown && root._cameraBatteryReported
            }

            InfoItem {
                Layout.alignment: Qt.AlignVCenter
                caption: root._gimbal && root._gimbalController.gimbals.count > 1
                         ? qsTr("Gimbal %1-%2").arg(root._gimbal.managerCompid.valueString).arg(root._gimbal.deviceId.valueString) : qsTr("Gimbal")
                value: !root._gimbal ? "" : (root._gimbal.retracted ? qsTr("Retracted") : (root._gimbal.yawLock ? qsTr("Hold Heading") : qsTr("Follow Vehicle")))
                valueObjectName: "flyViewCameraStrip_gimbal"
                tab: CameraPanel.Tab.Gimbal
                visible: root._infoShown && !!root._gimbal
            }

            RowLayout {
                id: iconRow
                Layout.alignment: Qt.AlignVCenter
                // The buttons' own padding is enough for a mouse
                spacing: ScreenTools.isMobile ? root._margins : 0

                FlyViewCameraZoomControl {
                    objectName: "flyViewCameraStrip_zoom"
                    camera: root._camera
                    spacing: iconRow.spacing
                    buttonSize: root._buttonSize
                    visible: root._zoomShown
                }

                StripIcon {
                    objectName: "flyViewCameraStrip_trackingButton"
                    source: "/qmlimages/TrackingIcon.svg"
                    backgroundColor: {
                        switch (root._trackingShown ? root._camera.trackingState : MavlinkCameraControlInterface.TRACKING_OFF) {
                        case MavlinkCameraControlInterface.TRACKING_CHOOSING:
                            return qgcPal.accent
                        case MavlinkCameraControlInterface.TRACKING_ACTIVE:
                            return qgcPal.successIndicator
                        default:
                            return "transparent"
                        }
                    }
                    visible: root._trackingShown

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root._camera.toggleTracking()
                    }
                }

                QGCLabel {
                    objectName: "flyViewCameraStrip_trackingMessage"
                    Layout.maximumWidth: root.maximumWidth - root._buttonSize - iconRow.spacing - Layout.leftMargin - Layout.rightMargin - (root._smallMargins * 2)
                    Layout.leftMargin: ScreenTools.defaultFontPixelWidth
                    Layout.rightMargin: root._smallMargins
                    wrapMode: Text.WordWrap
                    visible: root._trackingMessageShown
                    text: {
                        if (!root._choosingTarget) {
                            return qsTr("Target lost")
                        }
                        if (!root._camera.supportsTrackingRect) {
                            return qsTr("Click a target")
                        }
                        return root._camera.supportsTrackingPoint ? qsTr("Click a target or drag a box around it") : qsTr("Drag a box around a target")
                    }
                }

                // The whole strip opens the panel; the gear says so, and keeps the strip for a camera with nothing else
                // to show
                StripIcon {
                    objectName: "flyViewCameraStrip_settingsIcon"
                    source: "/res/gear-black.svg"
                    visible: root._panelAvailable && root.showCameraInfo
                }

                VideoFullScreenButton {
                    objectName: "flyViewFullScreenButton"
                    showBackground: false
                    iconColor: qgcPal.textPrimary
                    visible: root.showFullScreenButton && !root._trackingMessageShown
                    onToggled: root.fullScreenToggled()
                }
            }
        }
    }
}
