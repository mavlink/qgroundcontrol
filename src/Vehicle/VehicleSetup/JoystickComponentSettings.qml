import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls
import QGroundControl.FactControls

ColumnLayout {
    id: root
    spacing: ScreenTools.defaultFontPixelHeight / 2

    required property var joystick

    readonly property var _joystickSettings: joystick.settings
    readonly property bool _negativeThrustAvailable: globals.activeVehicle.supports.negativeThrust && _joystickSettings.negativeThrust.userVisible

    // ConfigParamCell shares these between its cells to flag settings which need a reboot, which these don't
    property var _initialValues: Object.create(null)

    QGCPalette { id: qgcPal }

    function _settingFact(name) {
        return _joystickSettings[name]
    }

    ConfigRow {
        title: qsTr("Throttle")
        active: _joystickSettings.throttleModeCenterZero.rawValue || _joystickSettings.negativeThrust.rawValue
        visible: _joystickSettings.throttleModeCenterZero.userVisible || _negativeThrustAvailable

        cellsData: QGCCaptionCell {
            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Center stick is zero throttle")
                fact: _joystickSettings.throttleModeCenterZero
                visible: fact.userVisible
            }

            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Spring loaded throttle smoothing")
                fact: _joystickSettings.throttleSmoothing
                visible: fact.userVisible && _joystickSettings.throttleModeCenterZero.rawValue
            }

            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Negative Thrust")
                fact: _joystickSettings.negativeThrust
                visible: _negativeThrustAvailable
            }
        }
    }

    ConfigRow {
        title: qsTr("Stick Response")
        active: _joystickSettings.exponentialPct.rawValue > 0
        showSeparator: true

        ConfigNote {
            text: qsTr("Higher values make the sticks less sensitive around the center.")
        }

        cellsData: ConfigParamCell {
            cell: ({ "param": "exponentialPct", "label": qsTr("Stick Exponential"), "slider": { "step": 10 } })
            factFor: root._settingFact
            initialValues: root._initialValues
        }
    }

    ConfigRow {
        title: qsTr("Raw Joystick")
        active: joystick.rawJoystickMode
        showSeparator: true
        visible: joystick.gamepadMappingAvailable

        ConfigNote {
            text: qsTr("Ignores the gamepad mapping. Turn this on if some axes only show half their range (common for RC transmitters like OpenTX/EdgeTX radios). Changing it requires recalibration.")
        }

        ConfigNote {
            color: qgcPal.warningText
            text: qsTr("Some inputs rest off-center in a way typical of a misdetected RC transmitter. If calibration fails, turn this on.")
            visible: joystick.gamepadMappingSuspect && !joystick.rawJoystickMode
        }

        cellsData: QGCCaptionCell {
            QGCCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Use as raw joystick")
                checked: joystick.rawJoystickMode
                onClicked: joystick.setRawJoystickMode(checked)
            }
        }
    }
}
