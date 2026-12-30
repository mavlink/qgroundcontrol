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
    readonly property var _additionalAxisFacts: [
        _joystickSettings.enableAdditionalAxis1, _joystickSettings.enableAdditionalAxis2, _joystickSettings.enableAdditionalAxis3,
        _joystickSettings.enableAdditionalAxis4, _joystickSettings.enableAdditionalAxis5, _joystickSettings.enableAdditionalAxis6
    ]
    readonly property bool _extensionsEnabled: _joystickSettings.enableManualControlPitchExtension.rawValue ||
                                               _joystickSettings.enableManualControlRollExtension.rawValue
    readonly property bool _additionalAxesEnabled: _additionalAxisFacts.some(fact => fact.rawValue)
    readonly property bool _additionalAxesUseManualControl: _joystickSettings.additionalAxesFunction.rawValue == 0

    // ConfigParamCell shares these between its cells to flag settings which need a reboot, which these don't
    property var _initialValues: Object.create(null)

    function _settingFact(name) {
        return _joystickSettings[name]
    }

    ConfigRow {
        title: qsTr("Circle Correction")
        active: _joystickSettings.circleCorrection.rawValue
        visible: _joystickSettings.circleCorrection.userVisible

        cellsData: QGCCaptionCell {
            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Enable")
                fact: _joystickSettings.circleCorrection
            }
        }
    }

    ConfigRow {
        title: qsTr("Update Rates")
        active: true
        showSeparator: true
        visible: _joystickSettings.axisFrequencyHz.userVisible || _joystickSettings.buttonFrequencyHz.userVisible

        cellsData: [
            ConfigParamCell {
                cell: ({ "param": "axisFrequencyHz", "label": qsTr("Axis Update Frequency") })
                factFor: root._settingFact
                initialValues: root._initialValues
                visible: fact.userVisible
            },

            ConfigParamCell {
                cell: ({ "param": "buttonFrequencyHz", "label": qsTr("Button Repeat Frequency") })
                factFor: root._settingFact
                initialValues: root._initialValues
                visible: fact.userVisible
            }
        ]
    }

    ConfigRow {
        title: qsTr("MANUAL_CONTROL Extensions")
        active: _extensionsEnabled
        showSeparator: true
        visible: _joystickSettings.enableManualControlPitchExtension.userVisible || _joystickSettings.enableManualControlRollExtension.userVisible

        ConfigNote {
            text: qsTr("Changing these requires recalibration.")
        }

        cellsData: QGCCaptionCell {
            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Pitch")
                fact: _joystickSettings.enableManualControlPitchExtension
                visible: fact.userVisible
            }

            FactCheckBoxSlider {
                Layout.fillWidth: true
                text: qsTr("Roll")
                fact: _joystickSettings.enableManualControlRollExtension
                visible: fact.userVisible
            }
        }
    }

    ConfigRow {
        title: qsTr("Additional Axes")
        active: _additionalAxesEnabled
        showSeparator: true
        visible: _additionalAxisFacts.some(fact => fact.userVisible)

        ConfigNote {
            text: qsTr("Turning axes on or off requires recalibration.")
        }

        cellsData: [
            QGCCaptionCell {
                caption: qsTr("Send Using")

                QGCRadioButton {
                    text: qsTr("MANUAL_CONTROL")
                    checked: _additionalAxesUseManualControl
                    onClicked: _joystickSettings.additionalAxesFunction.rawValue = 0
                }

                QGCRadioButton {
                    text: qsTr("RC_CHANNELS_OVERRIDE")
                    checked: !_additionalAxesUseManualControl
                    onClicked: _joystickSettings.additionalAxesFunction.rawValue = 1
                }
            },

            QGCCaptionCell {
                caption: qsTr("Axes")

                Repeater {
                    model: _additionalAxisFacts

                    FactCheckBoxSlider {
                        Layout.fillWidth: true
                        text: _additionalAxesUseManualControl ? qsTr("Aux%1").arg(index + 1) : qsTr("Channel %1").arg(index + 5)
                        fact: modelData
                        visible: fact.userVisible

                        required property int index
                        required property var modelData
                    }
                }
            }
        ]
    }
}
