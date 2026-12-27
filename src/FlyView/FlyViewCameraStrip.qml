pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.VideoManager

/// Camera strip under the toolbar at the right edge: values captioned in a small font, side by side, then the
/// full screen video button. Hidden while it has nothing to show. Clicking it opens the camera settings.
Rectangle {
    id: root

    /// false: only the zoom, tracking and full screen buttons, as while the video is full screen
    property bool showInfo: true
    property bool showFullScreenButton: false
    /// The zoom level and buttons of a camera that can zoom; they stay in full screen
    property bool showZoom: false
    /// The camera tracking button; it stays in full screen
    property bool showTrackingButton: false

    readonly property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _cameraManager: _activeVehicle ? _activeVehicle.cameraManager : null
    readonly property var _camera: _cameraManager ? _cameraManager.currentCameraInstance : null
    // From the camera, not the items' own visible: under a hidden parent that reads false, and the strip would stay hidden
    readonly property bool _cameraStorageReady: !!_camera && _camera.storageStatus === MavlinkCameraControlInterface.STORAGE_READY
    readonly property bool _cameraBatteryReported: !!_camera && _camera.batteryRemaining >= 0
    // Each is null while the camera's definition says the setting does not apply, as ISO under auto exposure
    readonly property var _shutterSpeedFact: _camera ? _camera.shutterSpeed : null
    readonly property var _isoFact: _camera ? _camera.iso : null
    readonly property var _evFact: _camera ? _camera.ev : null
    readonly property var _apertureFact: _camera ? _camera.aperture : null
    readonly property bool _zoomShown: showZoom && !!_camera && _camera.hasZoom
    readonly property bool _trackingShown: showTrackingButton && !!_camera && _camera.hasTracking
    // Not in full screen, where the strip is only for the video shown
    readonly property bool _settingsAvailable: showInfo && !!_camera
    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    readonly property real _smallMargins: ScreenTools.defaultFontPixelWidth / 2
    // As VideoFullScreenButton's
    readonly property real _buttonSize: Math.max(ScreenTools.implicitButtonHeight, ScreenTools.minTouchPixels)

    property var _settingsDialog: null

    signal fullScreenToggled()

    // The strip outlives the vehicle, so the dialog it opened must not: its camera goes with the vehicle
    on_CameraManagerChanged: {
        if (_settingsDialog) {
            _settingsDialog.close()
        }
    }

    implicitWidth: itemRow.implicitWidth + (_smallMargins * 2)
    implicitHeight: itemRow.height + (_smallMargins * 2)
    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.5)
    radius: _margins
    visible: _settingsAvailable || showFullScreenButton || _zoomShown || _trackingShown

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    component InfoItem: ColumnLayout {
        id: item

        required property string caption
        required property string value
        required property string valueObjectName

        spacing: 0

        QGCLabel {
            Layout.alignment: Qt.AlignHCenter
            text: item.caption
            font.pointSize: ScreenTools.smallFontPointSize
        }

        QGCLabel {
            objectName: item.valueObjectName
            Layout.alignment: Qt.AlignHCenter
            text: item.value
        }
    }

    component SettingInfoItem: InfoItem {
        required property var fact

        Layout.alignment: Qt.AlignVCenter
        value: fact ? fact.enumOrValueString : ""
        visible: root.showInfo && !!fact
    }

    component StripIcon: Item {
        id: stripIcon

        required property url source
        property color color: qgcPal.textPrimary

        implicitWidth: root._buttonSize
        implicitHeight: implicitWidth

        QGCColoredImage {
            anchors.centerIn: parent
            width: parent.width * 0.6
            height: width
            sourceSize.height: height
            source: stripIcon.source
            fillMode: Image.PreserveAspectFit
            color: stripIcon.color
        }
    }

    // Takes every click and wheel turn, which would otherwise reach the video or map below
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: root._settingsAvailable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onWheel: (wheel) => { wheel.accepted = true }
        onClicked: {
            if (root._settingsAvailable) {
                root._settingsDialog = settingsDialogFactory.open({ cameraManager: root._cameraManager })
            }
        }
    }

    QGCPopupDialogFactory {
        id: settingsDialogFactory

        dialogComponent: settingsDialogComponent
    }

    Component {
        id: settingsDialogComponent

        CameraSettingsDialog {
            onClosed: root._settingsDialog = null
        }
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

        SettingInfoItem {
            caption: qsTr("Shutter")
            fact: root._shutterSpeedFact
            valueObjectName: "flyViewCameraStrip_shutterSpeed"
        }

        SettingInfoItem {
            caption: qsTr("ISO")
            fact: root._isoFact
            valueObjectName: "flyViewCameraStrip_iso"
        }

        SettingInfoItem {
            caption: qsTr("EV")
            fact: root._evFact
            valueObjectName: "flyViewCameraStrip_ev"
        }

        SettingInfoItem {
            caption: qsTr("Aperture")
            fact: root._apertureFact
            valueObjectName: "flyViewCameraStrip_aperture"
        }

        InfoItem {
            Layout.alignment: Qt.AlignVCenter
            caption: qsTr("Free")
            value: root._cameraStorageReady ? root._camera.storageFreeStr : ""
            valueObjectName: "flyViewCameraStrip_free"
            visible: root.showInfo && root._cameraStorageReady
        }

        InfoItem {
            Layout.alignment: Qt.AlignVCenter
            caption: qsTr("Camera Battery")
            value: root._cameraBatteryReported ? root._camera.batteryRemainingStr : ""
            valueObjectName: "flyViewCameraStrip_battery"
            visible: root.showInfo && root._cameraBatteryReported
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
                color: root._trackingShown && root._camera.trackingEnabled ? qgcPal.colorRed : qgcPal.textPrimary
                visible: root._trackingShown

                MouseArea {
                    anchors.fill: parent
                    // Turning tracking off also stops it
                    onClicked: root._camera.trackingEnabled = !root._camera.trackingEnabled
                }
            }

            // The whole strip opens the settings; the gear says so, and keeps the strip for a camera with nothing else to show
            StripIcon {
                objectName: "flyViewCameraStrip_settingsIcon"
                source: "/res/gear-black.svg"
                visible: root._settingsAvailable
            }

            VideoFullScreenButton {
                objectName: "flyViewFullScreenButton"
                showBackground: false
                iconColor: qgcPal.textPrimary
                visible: root.showFullScreenButton
                onToggled: root.fullScreenToggled()
            }
        }
    }
}
