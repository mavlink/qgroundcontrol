import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// The Gimbal tab of CameraPanel: which gimbal is active, its commands, and the gimbal control settings
ColumnLayout {
    spacing: ScreenTools.defaultFontPixelHeight / 2

    required property var activeVehicle

    readonly property var gimbalController: activeVehicle.gimbalController
    readonly property var gimbals: gimbalController.gimbals
    readonly property var activeGimbal: gimbalController.activeGimbal
    readonly property bool multiGimbalSetup: gimbals.count > 1
    readonly property bool joystickButtonsAvailable: joystickManager.activeJoystickEnabledForActiveVehicle
    readonly property var _gimbalControllerSettings: QGroundControl.settingsManager.gimbalControllerSettings

    /// Names a gimbal as "<manager compid>-<device id>", e.g. "154-1", so that gimbals
    /// belonging to different managers can be told apart.
    function gimbalName(gimbal) {
        return gimbal ? (gimbal.managerCompid.valueString + "-" + gimbal.deviceId.valueString) : ""
    }

    QGCGroupBox {
        heading: qsTr("Active Gimbal")
        visible: multiGimbalSetup

        QGCComboBox {
            id:                     gimbalSelectorCombo
            Layout.fillWidth:       true
            visible:                multiGimbalSetup
            onActivated: (index) => { gimbalController.activeGimbal = gimbals.get(index) }

            function _updateComboModel() {
                let gimbalModel = []
                let activeIndex = -1
                for (var i = 0; i < gimbals.count; i++) {
                    var gimbal = gimbals.get(i)
                    gimbalModel.push(gimbal.deviceName ?
                                         qsTr("%1 (%2)").arg(gimbal.deviceName).arg(gimbalName(gimbal)) :
                                         qsTr("Gimbal %1").arg(gimbalName(gimbal)))
                    if (gimbal === activeGimbal) {
                        activeIndex = i
                    }
                }
                gimbalSelectorCombo.model = gimbalModel
                gimbalSelectorCombo.currentIndex = activeIndex
            }

            Component.onCompleted:  _updateComboModel()
            Connections {
                target: gimbals
                function onCountChanged(count) { _updateComboModel() }
            }
            Instantiator {
                model: gimbals
                delegate: Connections {
                    target: object
                    function onDeviceNameChanged() { gimbalSelectorCombo._updateComboModel() }
                }
            }
        }
    }

    QGCGroupBox {
        heading:        qsTr("Commands")
        showDividers:   false

        QGCCheckBoxSlider {
            objectName: "cameraPanel_holdHeadingSwitch"
            Layout.fillWidth: true
            text: qsTr("Hold Heading")
            checked: activeGimbal.yawLock
            visible: activeGimbal.supportsYawLock
            onClicked: {
                gimbalController.setGimbalYawLock(checked)
                // Show what the gimbal reports: it may refuse
                checked = Qt.binding(() => activeGimbal.yawLock)
            }
        }

        GridLayout {
            Layout.fillWidth:   true
            columns:            2
            uniformCellWidths:  true

            QGCButton {
                Layout.fillWidth:   true
                text:               qsTr("Look Forward")
                onClicked: {
                    gimbalController.centerGimbal()
                    mainWindow.closeIndicatorDrawer()
                }
            }

            QGCButton {
                Layout.fillWidth:   true
                text:               qsTr("Look Down")
                onClicked: {
                    gimbalController.tilt90Gimbal()
                    mainWindow.closeIndicatorDrawer()
                }
            }

            QGCButton {
                Layout.fillWidth:   true
                text:               qsTr("Look at Home")
                onClicked: {
                    activeVehicle.guidedModeROI(activeVehicle.homePosition, 0)
                    mainWindow.closeIndicatorDrawer()
                }
            }

            QGCButton {
                Layout.fillWidth:   true
                text:               qsTr("Retract")
                visible:            activeGimbal.supportsRetract
                onClicked: {
                    gimbalController.setGimbalRetract(true)
                    mainWindow.closeIndicatorDrawer()
                }
            }

            QGCButton {
                Layout.fillWidth:   true
                text:               activeGimbal.gimbalHaveControl ? qsTr("Release Control") : qsTr("Acquire Control")
                visible:            _gimbalControllerSettings.toolbarIndicatorShowAcquireReleaseControl.rawValue
                onClicked: {
                    activeGimbal.gimbalHaveControl ? gimbalController.releaseGimbalControl() : gimbalController.acquireGimbalControl()
                    mainWindow.closeIndicatorDrawer()
                }
            }
        }
    }

    QGCGroupBox {
        heading: qsTr("Hold or Drag on Video")
        headingDescription: qsTr("Fields of view apply to cameras that don't report their own")
        showDividers: false

        LabelledFactTextField {
            label: qsTr("Horizontal FOV")
            fact: _gimbalControllerSettings.cameraHFov
        }

        LabelledFactTextField {
            label: qsTr("Vertical FOV")
            fact: _gimbalControllerSettings.cameraVFov
        }

        LabelledFactTextField {
            label: qsTr("Max drag speed")
            fact: _gimbalControllerSettings.cameraSlideSpeed
        }
    }

    QGCGroupBox {
        heading:        qsTr("Zoom speed")
        showDividers:   false

        LabelledFactTextField {
            label:      qsTr("Max speed (min zoom)")
            fact:       _gimbalControllerSettings.zoomMaxSpeed
        }

        LabelledFactTextField {
            label:      qsTr("Min speed (max zoom)")
            fact:       _gimbalControllerSettings.zoomMinSpeed
        }

    }

    QGCGroupBox {
        LabelledFactTextField {
            label:      qsTr("Joystick buttons speed:")
            fact:       _gimbalControllerSettings.joystickButtonsSpeed
            enabled:    joystickButtonsAvailable && _gimbalControllerSettings.userVisible
        }

        FactCheckBoxSlider {
            Layout.fillWidth:   true
            text:               qsTr("Show gimbal Azimuth indicator in map")
            fact:               _gimbalControllerSettings.showAzimuthIndicatorOnMap
        }

        FactCheckBoxSlider {
            Layout.fillWidth:   true
            text:               qsTr("Show Acquire/Release control button")
            fact:               _gimbalControllerSettings.toolbarIndicatorShowAcquireReleaseControl
        }

        FactCheckBoxSlider {
            Layout.fillWidth:   true
            text:               qsTr("Keep Hold Heading on with Look Forward and Look Down")
            fact:               _gimbalControllerSettings.preserveYawLockOnPositionCommands
        }
    }
}
