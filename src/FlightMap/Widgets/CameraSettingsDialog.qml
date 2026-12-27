import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls
import QGroundControl.VideoManager

/// Settings of the vehicle's current camera: its MAVLink camera definition settings, storage, and how video is shown
QGCPopupDialog {
    title: qsTr("Settings")
    buttons: Dialog.Close

    required property var cameraManager

    readonly property var _cameraManager: cameraManager
    readonly property var _camera: cameraManager.currentCameraInstance
    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    // The thermal stream on display may belong to another camera of the vehicle than the current one.
    readonly property bool _thermalShown: QGroundControl.videoManager.hasThermal

    property bool _multipleMavlinkCameras: _cameraManager.cameras.count > 1
    property bool _multipleMavlinkCameraStreams: _camera.streamLabels.length > 1
    property bool _cameraStorageSupported: _camera.storageStatus !== MavlinkCameraControlInterface.STORAGE_NOT_SUPPORTED

    ColumnLayout {
        spacing: _margins

        GridLayout {
            id: gridLayout
            flow: GridLayout.TopToBottom
            rows: dynamicRows + _camera.activeSettings.length

            property int dynamicRows: 8

            // First column
            QGCLabel {
                text: qsTr("Camera")
                visible: _multipleMavlinkCameras
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Video Stream")
                visible: _multipleMavlinkCameraStreams
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Thermal View Mode")
                visible: _thermalShown
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Blend Opacity")
                visible: _thermalShown && _camera.thermalMode === MavlinkCameraControlInterface.THERMAL_BLEND
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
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
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Photo Interval (seconds)")
                visible: _camera.canTakePhoto && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Reset Camera Defaults")
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            QGCLabel {
                text: qsTr("Storage")
                visible: _cameraStorageSupported
                onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
            }

            // Second column
            QGCComboBox {
                Layout.fillWidth: true
                sizeToContents: true
                model: _cameraManager.cameraLabels
                currentIndex: _cameraManager.currentCamera
                visible: _multipleMavlinkCameras
                onActivated: (index) => { _cameraManager.currentCamera = index }
            }

            QGCComboBox {
                Layout.fillWidth: true
                sizeToContents: true
                model: _camera.streamLabels
                currentIndex: _camera.currentStream
                visible: _multipleMavlinkCameraStreams
                onActivated: (index) => { _camera.currentStream = index }
            }

            QGCComboBox {
                Layout.fillWidth: true
                sizeToContents: true
                model: [ qsTr("Off"), qsTr("Blend"), qsTr("Full"), qsTr("Picture In Picture") ]
                currentIndex: _camera.thermalMode
                visible: _thermalShown
                onActivated: (index) => { _camera.thermalMode = index }
            }

            QGCSlider {
                Layout.fillWidth: true
                to: 100
                from: 0
                value: _camera.thermalOpacity
                live: true
                visible: _thermalShown && _camera.thermalMode === MavlinkCameraControlInterface.THERMAL_BLEND
                onMoved: _camera.thermalOpacity = value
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
                visible: _camera.canTakePhoto && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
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
                visible: _cameraStorageSupported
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

        VideoDisplaySettingsGroup {
            visible: _camera.hasVideoStream
        }
    }
}
