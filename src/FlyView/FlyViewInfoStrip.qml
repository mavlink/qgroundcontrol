pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.VideoManager

/// Information strip under the toolbar at the right edge: values captioned in a small font, side by side, then the
/// full screen video button. Hidden while it has nothing to show. Clicking it opens the camera settings.
Rectangle {
    id: root

    /// false: only the full screen button, as while the video is full screen
    property bool showInfo: true
    property bool showFullScreenButton: false
    /// The camera tracking button, beside the full screen button; it stays in full screen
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
    readonly property bool _trackingShown: showTrackingButton && !!_camera && _camera.hasTracking
    readonly property bool _cameraExposureShown: !!_shutterSpeedFact || !!_isoFact || !!_evFact || !!_apertureFact
    // Not in full screen, where the strip is only the button that leaves it
    readonly property bool _settingsAvailable: showInfo && !!_camera
    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    readonly property real _smallMargins: ScreenTools.defaultFontPixelWidth / 2

    property var _settingsDialog: null

    // The strip outlives the vehicle, so the dialog it opened must not: its camera goes with the vehicle
    on_CameraManagerChanged: {
        if (_settingsDialog) {
            _settingsDialog.close()
        }
    }

    implicitWidth: itemRow.implicitWidth + (_smallMargins * 2)
    implicitHeight: itemRow.implicitHeight + (_smallMargins * 2)
    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.5)
    radius: _margins
    visible: _settingsAvailable || showFullScreenButton || _trackingShown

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

        Layout.alignment: Qt.AlignTop
        value: fact ? fact.enumOrValueString : ""
        visible: root.showInfo && !!fact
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

    // Anchored top right, so that the full screen button stays under the finger as the items before it come and go
    RowLayout {
        id: itemRow
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: root._smallMargins
        spacing: root._margins

        // The whole strip opens the settings; the gear says so, and keeps the strip for a camera with nothing else to show
        QGCColoredImage {
            objectName: "flyViewInfoStrip_settingsIcon"
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredHeight: ScreenTools.defaultFontPixelHeight * 1.5
            Layout.preferredWidth: Layout.preferredHeight
            sourceSize.height: Layout.preferredHeight
            source: "/res/gear-black.svg"
            fillMode: Image.PreserveAspectFit
            color: qgcPal.textPrimary
            visible: root._settingsAvailable
        }

        SettingInfoItem {
            caption: qsTr("Shutter")
            fact: root._shutterSpeedFact
            valueObjectName: "flyViewInfoStrip_cameraShutterSpeed"
        }

        SettingInfoItem {
            caption: qsTr("ISO")
            fact: root._isoFact
            valueObjectName: "flyViewInfoStrip_cameraIso"
        }

        SettingInfoItem {
            caption: qsTr("EV")
            fact: root._evFact
            valueObjectName: "flyViewInfoStrip_cameraEv"
        }

        SettingInfoItem {
            caption: qsTr("Aperture")
            fact: root._apertureFact
            valueObjectName: "flyViewInfoStrip_cameraAperture"
        }

        InfoItem {
            Layout.alignment: Qt.AlignTop
            caption: qsTr("Free")
            value: root._cameraStorageReady ? root._camera.storageFreeStr : ""
            valueObjectName: "flyViewInfoStrip_cameraFree"
            visible: root.showInfo && root._cameraStorageReady
        }

        InfoItem {
            Layout.alignment: Qt.AlignTop
            caption: qsTr("Camera Battery")
            value: root._cameraBatteryReported ? root._camera.batteryRemainingStr : ""
            valueObjectName: "flyViewInfoStrip_cameraBattery"
            visible: root.showInfo && root._cameraBatteryReported
        }

        Item {
            objectName: "flyViewInfoStrip_trackingButton"
            Layout.alignment: Qt.AlignTop
            implicitWidth: Math.max(ScreenTools.implicitButtonHeight, ScreenTools.minTouchPixels)
            implicitHeight: implicitWidth
            visible: root._trackingShown

            QGCColoredImage {
                anchors.centerIn: parent
                width: parent.width * 0.6
                height: width
                sourceSize.height: height
                source: "/qmlimages/TrackingIcon.svg"
                fillMode: Image.PreserveAspectFit
                color: root._trackingShown && root._camera.trackingEnabled ? qgcPal.colorRed : qgcPal.textPrimary
            }

            MouseArea {
                anchors.fill: parent
                // Turning tracking off also stops it
                onClicked: root._camera.trackingEnabled = !root._camera.trackingEnabled
            }
        }

        VideoFullScreenButton {
            objectName: "flyViewFullScreenButton"
            showBackground: false
            iconColor: qgcPal.textPrimary
            Layout.alignment: Qt.AlignTop
            visible: root.showFullScreenButton
        }
    }
}
