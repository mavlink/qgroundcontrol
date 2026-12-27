import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// The Camera tab of CameraPanel: the settings of the vehicle's current camera, those of its MAVLink camera definition
/// among them, and its storage
GridLayout {
    flow: GridLayout.TopToBottom
    // A setting takes one row in each of the two columns. Every camera has the reset and those of its definition.
    rows: [_multipleCameras, _multipleStreams, _camera.canTakePhoto, _timeLapse, _storageSupported].filter(Boolean).length
          + _camera.activeSettings.length + 1

    required property var cameraManager

    readonly property var _camera: cameraManager.currentCameraInstance
    readonly property bool _multipleCameras: cameraManager.cameras.count > 1
    readonly property bool _multipleStreams: _camera.streamLabels.length > 1
    readonly property bool _timeLapse: _camera.canTakePhoto && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
    readonly property bool _storageSupported: _camera.storageStatus !== MavlinkCameraControlInterface.STORAGE_NOT_SUPPORTED

    // First column
    QGCLabel {
        text: qsTr("Camera")
        visible: _multipleCameras
    }

    QGCLabel {
        text: qsTr("Video Stream")
        visible: _multipleStreams
    }

    // Mavlink Camera Protocol active settings
    Repeater {
        model: _camera.activeSettings

        QGCLabel {
            text: _camera.getFact(modelData).shortDescription
        }
    }

    QGCLabel {
        text: qsTr("Photo Mode")
        visible: _camera.canTakePhoto
    }

    QGCLabel {
        text: qsTr("Photo Interval (seconds)")
        visible: _timeLapse
    }

    QGCLabel {
        text: qsTr("Reset Camera Defaults")
    }

    QGCLabel {
        text: qsTr("Storage")
        visible: _storageSupported
    }

    // Second column
    QGCComboBox {
        Layout.fillWidth: true
        sizeToContents: true
        model: cameraManager.cameraLabels
        currentIndex: cameraManager.currentCamera
        visible: _multipleCameras
        onActivated: (index) => { cameraManager.currentCamera = index }
    }

    QGCComboBox {
        Layout.fillWidth: true
        sizeToContents: true
        model: _camera.streamLabels
        currentIndex: _camera.currentStream
        visible: _multipleStreams
        onActivated: (index) => { _camera.currentStream = index }
    }

    // Mavlink Camera Protocol active settings
    Repeater {
        model: _camera.activeSettings

        RowLayout {
            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelWidth

            property var _fact: _camera.getFact(modelData)
            property bool _isBool: _fact.typeIsBool
            property bool _isCombo: !_isBool && _fact.enumStrings.length > 0
            property bool _isSlider: _fact && !isNaN(_fact.increment)
            property bool _isEdit: !_isBool && !_isSlider && _fact.enumStrings.length < 1
            property bool _isReadOnly: _fact && _fact.readOnly

            FactComboBox {
                Layout.fillWidth: true
                sizeToContents: true
                fact: parent._fact
                indexModel: false
                visible: parent._isCombo
                enabled: !parent._isReadOnly
            }
            FactTextField {
                Layout.fillWidth: true
                fact: parent._fact
                visible: parent._isEdit
                enabled: !parent._isReadOnly
            }
            QGCSlider {
                Layout.fillWidth: true
                to: parent._fact.max
                from: parent._fact.min
                stepSize: parent._fact.increment
                visible: parent._isSlider
                enabled: !parent._isReadOnly
                live: false
                property bool initialized: false

                onValueChanged: {
                    if (!initialized) {
                        return
                    }
                    parent._fact.value = value
                }

                Component.onCompleted: {
                    value = parent._fact.value
                    initialized = true
                }
            }
            QGCCheckBoxSlider {
                checked: parent._fact ? parent._fact.value : false
                visible: parent._isBool
                enabled: !parent._isReadOnly
                onClicked: parent._fact.value = checked ? 1 : 0
            }
        }
    }

    QGCComboBox {
        Layout.fillWidth: true
        sizeToContents: true
        model: [ qsTr("Single"), qsTr("Time Lapse") ]
        currentIndex: _camera.photoCaptureMode
        visible: _camera.canTakePhoto
        onActivated: (index) => { _camera.photoCaptureMode = index }
    }

    QGCSlider {
        Layout.fillWidth: true
        to: 60
        from: 1
        stepSize: 1
        value: _camera.photoLapse
        displayValue: true
        live: true
        visible: _timeLapse
        onMoved: _camera.photoLapse = value
    }

    QGCButton {
        Layout.fillWidth: true
        text: qsTr("Reset")
        onClicked: resetPrompt.open()
        MessageDialog {
            id: resetPrompt
            title: qsTr("Reset Camera to Factory Settings")
            text: qsTr("Confirm resetting all settings?")
            buttons: MessageDialog.Yes | MessageDialog.No

            onButtonClicked: function (button, role) {
                switch (button) {
                case MessageDialog.Yes:
                    _camera.resetSettings()
                    resetPrompt.close()
                    break;
                case MessageDialog.No:
                    resetPrompt.close()
                    break;
                }
            }
        }
    }

    QGCButton {
        Layout.fillWidth: true
        text: qsTr("Format")
        visible: _storageSupported
        onClicked: formatPrompt.open()
        MessageDialog {
            id: formatPrompt
            title: qsTr("Format Camera Storage")
            text: qsTr("Confirm erasing all files?")
            buttons: MessageDialog.Yes | MessageDialog.No

            onButtonClicked: function (button, role) {
                switch (button) {
                case MessageDialog.Yes:
                    _camera.formatCard()
                    formatPrompt.close()
                    break;
                case MessageDialog.No:
                    formatPrompt.close()
                    break;
                }
            }
        }
    }
}
