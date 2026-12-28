import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// The Camera tab of CameraPanel: the settings of the vehicle's current camera, those of its MAVLink camera definition
/// among them, and its storage and battery
ColumnLayout {
    id: root

    required property var cameraManager

    readonly property var _camera: cameraManager.currentCameraInstance
    readonly property bool _multipleCameras: cameraManager.cameras.count > 1
    readonly property bool _multipleStreams: _camera.streamLabels.length > 1
    readonly property bool _timeLapse: _camera.hasImageCapture && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
    readonly property bool _storageSupported: _camera.storageStatus !== MavlinkCameraControlInterface.STORAGE_NOT_SUPPORTED
    readonly property bool _storageReady: _camera.storageStatus === MavlinkCameraControlInterface.STORAGE_READY
    readonly property bool _batteryReported: _camera.batteryRemaining >= 0
    readonly property real _controlWidth: ScreenTools.defaultFontPixelWidth * 20

    // A camera definition doesn't group its settings, so they are sorted by name: by the whole name, or else by what comes
    // before the first underscore. A setting that matches no section goes in Other. Those listed by whole name come
    // first in their section, in the order listed: these are the common parameters of the MAVLink camera definition.
    readonly property var _sectionNames: ({
        camera: ["CAM"],
        image: ["CAM_EXPMODE", "CAM_EV", "CAM_ISO", "CAM_SHUTTERSPD", "CAM_APERTURE", "CAM_WBMODE", "CAM_METERING", "IMG"],
        video: ["CAM_VIDRES", "CAM_VIDFPS", "CAM_VIDFMT", "CAM_VIDFOV", "CAM_VIDSTREAM", "CAM_VIDEV", "CAM_VIDISO", "CAM_VIDSHUTSPD", "VIDEO"],
        recording: ["REC"],
        overlay: ["OSD"],
        tracking: ["TRACK"],
        survey: ["SURV"],
        opticalFlow: ["FLOW"],
        calibration: ["CAL"],
        other: [],
        photo: ["CAM_PHOTOFMT", "CAM_PHOTOQUAL", "CAM_PHOTOSIZE", "CAM_PHOTORATIO", "CAM_PHOTOEV", "CAM_PHOTOISO", "CAM_PHOTOSHUTSPD", "PHOTO"]
    })

    /// The names of the settings to show in each section, by its key in _sectionNames
    readonly property var _sectionSettings: {
        let settings = {}
        for (const section in _sectionNames) {
            settings[section] = []
        }
        for (const name of _camera.activeSettings) {
            // Mode and zoom have their own controls outside the panel, for a camera that reports the capability
            if ((name === "CAM_MODE" && _camera.hasModes) || (name === "CAM_ZOOM" && _camera.hasZoom)) {
                continue
            }
            settings[_sectionOf(name)].push(name)
        }
        for (const section in settings) {
            const known = _sectionNames[section].filter(name => settings[section].includes(name))
            settings[section] = known.concat(settings[section].filter(name => !known.includes(name)))
        }
        return settings
    }

    /// The camera a command was asked for. Another one can become the current one before the user confirms, and this
    /// is null once the camera is lost.
    property var _commandCamera: null

    function _sectionOf(name) {
        for (const key of [name, name.split("_")[0]]) {
            for (const section in _sectionNames) {
                if (_sectionNames[section].includes(key)) {
                    return section
                }
            }
        }
        return "other"
    }

    function _confirmCommand(title, question, command) {
        _commandCamera = _camera
        const text = _multipleCameras ? qsTr("%1: %2").arg(cameraManager.cameraLabels[cameraManager.currentCamera]).arg(question) : question
        QGroundControl.showMessageDialog(root, title, text, Dialog.Yes | Dialog.No, () => {
            if (_commandCamera) {
                command(_commandCamera)
            }
        })
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2

    component SettingRows: Repeater {
        id: settingRows

        required property var camera
        required property real controlWidth

        CameraPanelCameraSetting {
            required property string modelData

            fact: settingRows.camera.getFact(modelData)
            controlWidth: settingRows.controlWidth
        }
    }

    // Without a heading, as the tab already says Camera
    QGCGroupBox {
        showDividers: false
        visible: root._multipleCameras || root._multipleStreams || root._storageReady || root._batteryReported || root._sectionSettings.camera.length > 0

        LabelledComboBox {
            Layout.fillWidth: true
            label: qsTr("Camera")
            comboBoxPreferredWidth: Math.max(comboBox.implicitWidth, root._controlWidth)
            model: root.cameraManager.cameraLabels
            currentIndex: root.cameraManager.currentCamera
            visible: root._multipleCameras
            onActivated: (index) => { root.cameraManager.currentCamera = index }
        }

        LabelledComboBox {
            Layout.fillWidth: true
            label: qsTr("Video Stream")
            comboBoxPreferredWidth: Math.max(comboBox.implicitWidth, root._controlWidth)
            model: root._camera.streamLabels
            currentIndex: root._camera.currentStream
            visible: root._multipleStreams
            onActivated: (index) => { root._camera.currentStream = index }
        }

        LabelledLabel {
            objectName: "cameraPanel_freeStorage"
            Layout.fillWidth: true
            label: qsTr("Free Storage")
            labelText: root._camera.storageFreeStr
            visible: root._storageReady
        }

        LabelledLabel {
            objectName: "cameraPanel_battery"
            Layout.fillWidth: true
            label: qsTr("Camera Battery")
            labelText: root._camera.batteryRemainingStr
            visible: root._batteryReported
        }

        SettingRows {
            model: root._sectionSettings.camera
            camera: root._camera
            controlWidth: root._controlWidth
        }
    }

    Repeater {
        model: [
            { section: "image", heading: qsTr("Image") },
            { section: "video", heading: qsTr("Video") },
            { section: "recording", heading: qsTr("Recording") },
            { section: "overlay", heading: qsTr("Overlay") },
            { section: "tracking", heading: qsTr("Tracking") },
            { section: "survey", heading: qsTr("Survey") },
            { section: "opticalFlow", heading: qsTr("Optical Flow") },
            { section: "calibration", heading: qsTr("Calibration") },
            { section: "other", heading: qsTr("Other") }
        ]

        QGCGroupBox {
            required property var modelData

            objectName: "cameraPanel_section_" + modelData.section
            heading: modelData.heading
            showDividers: false
            visible: settingRows.model.length > 0

            SettingRows {
                id: settingRows

                model: root._sectionSettings[modelData.section]
                camera: root._camera
                controlWidth: root._controlWidth
            }
        }
    }

    QGCGroupBox {
        heading: qsTr("Photo Capture")
        headingDescription: root._camera.hasImageCapture ? qsTr("Time Lapse is shared by all cameras") : ""
        showDividers: false
        visible: root._camera.hasImageCapture || root._sectionSettings.photo.length > 0

        QGCCheckBoxSlider {
            objectName: "cameraPanel_timeLapseSwitch"
            Layout.fillWidth: true
            text: qsTr("Time Lapse")
            checked: root._timeLapse
            visible: root._camera.hasImageCapture
            onClicked: root._camera.photoCaptureMode = checked ? MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
                                                               : MavlinkCameraControlInterface.PHOTO_CAPTURE_SINGLE
        }

        CameraPanelCameraSetting {
            fact: QGroundControl.settingsManager.cameraSettings.photoLapse
            controlWidth: root._controlWidth
            visible: root._timeLapse
        }

        SettingRows {
            model: root._sectionSettings.photo
            camera: root._camera
            controlWidth: root._controlWidth
        }
    }

    QGCGroupBox {
        heading: qsTr("Commands")
        showDividers: false

        LabelledButton {
            Layout.fillWidth: true
            label: qsTr("Storage")
            buttonText: qsTr("Format")
            buttonPreferredWidth: root._controlWidth
            visible: root._storageSupported
            buttonObjectName: "cameraPanel_formatButton"
            onClicked: root._confirmCommand(qsTr("Format Camera Storage"), qsTr("Confirm erasing all files?"), camera => camera.formatCard())
        }

        LabelledButton {
            Layout.fillWidth: true
            label: qsTr("Reset Camera Defaults")
            buttonText: qsTr("Reset")
            buttonPreferredWidth: root._controlWidth
            buttonObjectName: "cameraPanel_resetButton"
            onClicked: root._confirmCommand(qsTr("Reset Camera to Factory Settings"), qsTr("Confirm resetting all settings?"), camera => camera.resetSettings())
        }
    }
}
