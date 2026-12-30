import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls
import QGroundControl.VehicleSetup
import QGroundControl.FactControls

SetupPage {
    pageComponent: joystickManager.activeJoystick ? pageComponent : noJoysticksComponent

    QGCPalette { id: qgcPal; colorGroupEnabled: enabled }

    Component {
        id: pageComponent

        ColumnLayout {
            id: root
            width: Math.max(availableWidth, implicitWidth)

            property Fact activeJoystickNameFact: QGroundControl.settingsManager.joystickManagerSettings.activeJoystickName
            property string activeJoystickName: activeJoystickNameFact.value
            property var activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
            property var activeJoystick: joystickManager.activeJoystick
            property bool activeJoystickCalibrated: activeJoystick ? activeJoystick.settings.calibrated.rawValue : false

            ConfigRowsPanel {
                RowLayout {
                    spacing: ScreenTools.defaultFontPixelWidth
                    visible: joystickCombo.visible || calibrationRequiredLabel.visible

                    QGCComboBox {
                        id: joystickCombo
                        sizeToContents: true
                        visible: activeJoystickName !== "" && QGroundControl.corePlugin.options.allowJoystickSelection

                        onActivated: (index) => { activeJoystickNameFact.rawValue = textAt(index) }

                        function _buildModel() {
                            const availableNames = joystickManager.availableJoystickNames || [];
                            const modelNames = [...availableNames];
                            if (activeJoystickName && !modelNames.includes(activeJoystickName)) {
                                modelNames.push(activeJoystickName);
                            }
                            joystickCombo.model = modelNames;
                        }

                        function _selectActiveJoystick() {
                            let index = joystickCombo.find(activeJoystickName)
                            if (index === -1) {
                                console.warn("Internal error: Active joystick name not in combo", activeJoystickName)
                            } else {
                                joystickCombo.currentIndex = index
                            }
                        }

                        function _recalc() {
                            _buildModel()
                            _selectActiveJoystick()
                        }

                        Component.onCompleted: _recalc()
                        Connections { target: root; function onActiveJoystickNameChanged() { joystickCombo._recalc() } }
                        Connections { target: joystickManager; function onAvailableJoystickNamesChanged() { joystickCombo._recalc() } }
                    }

                    QGCCheckBox {
                        text: qsTr("Enable")
                        checked: joystickManager.activeJoystickEnabledForActiveVehicle
                        enabled: activeJoystickCalibrated

                        onClicked: joystickManager.activeJoystickEnabledForActiveVehicle = checked
                    }

                    QGCLabel {
                        font.pointSize: ScreenTools.smallFontPointSize
                        text: qsTr("Not currently available")
                        visible: !activeJoystick
                    }

                    QGCLabel {
                        id: calibrationRequiredLabel
                        text: activeJoystickCalibrated ? qsTr("Calibrated") : qsTr("Requires Calibration")
                        enabled: !activeJoystickCalibrated
                    }
                }

                Loader {
                    Layout.fillWidth: true
                    sourceComponent: activeJoystick && !activeVehicle.armed ? configurationComponent : null
                }
            }

            Component {
                id: configurationComponent

                ColumnLayout {
                    id: configuration
                    spacing: _margins

                    readonly property var _joystick: configController.joystick

                    Component.onCompleted: {
                        // Start on the Buttons tab once calibrated. Not a binding, so that finishing or losing the
                        // calibration doesn't switch tabs.
                        tabs.currentIndex = activeJoystickCalibrated ? 1 : 0
                        configController.start()
                    }

                    JoystickConfigController {
                        id: configController
                        joystick: joystickManager.activeJoystick
                        statusText: calibrationCommands.statusText
                        cancelButton: calibrationCommands.cancelButton
                        nextButton: calibrationCommands.nextButton
                        joystickMode: true

                        onCalibrationCompleted: {
                            if (joystickManager.activeJoystickEnabledForActiveVehicle) {
                                return;
                            }
                            QGroundControl.showMessageDialog(
                                        root,
                                        qsTr("Enable Joystick"),
                                        qsTr("%1 calibration is complete. Enable it now?").arg(_joystick.name),
                                        Dialog.Yes | Dialog.No,
                                        function() { joystickManager.activeJoystickEnabledForActiveVehicle = true });
                        }

                        onHalfRangeStickSuspected: (stickFunctionName, channel) => {
                            if (!_joystick || !_joystick.gamepadMappingAvailable || _joystick.rawJoystickMode) {
                                return;
                            }
                            QGroundControl.showMessageDialog(
                                        root,
                                        qsTr("Joystick Misdetected as Gamepad?"),
                                        qsTr("The %1 input only moves through the top half of its range. This usually means an RC transmitter was misdetected as a gamepad.\n\nSwitch to raw joystick mode and calibrate again?").arg(stickFunctionName),
                                        Dialog.Yes | Dialog.No,
                                        function() { _joystick.setRawJoystickMode(true) });
                        }
                    }

                    QGCGroupBox {
                        id: tabs
                        showDividers: false

                        QGCGroupBoxTab {
                            title: qsTr("Calibration")
                            buttonObjectName: "joystick_calibrationTab"

                            ConfigNote {
                                text: qsTr("The deadband ignores small movements around the center of a stick.")
                            }

                            // Wraps the cells instead of widening the page
                            Flow {
                                Layout.fillWidth: true
                                Layout.minimumWidth: Math.max(attitudeCell.implicitWidth, transmitterCell.implicitWidth)
                                Layout.preferredWidth: Layout.minimumWidth
                                spacing: _margins

                                QGCCaptionCell {
                                    id: attitudeCell

                                    RemoteControlAttitudeControls {
                                        spacing: _margins
                                        barColor: qgcPal.windowInset
                                        controller: configController
                                        joystickSettings: _joystick ? _joystick.settings : null
                                    }
                                }

                                QGCCaptionCell {
                                    id: transmitterCell
                                    caption: qsTr("Transmitter")

                                    RemoteControlStickDisplay {
                                        controller: configController
                                    }
                                }
                            }

                            QGCCaptionCell {
                                Layout.fillWidth: true

                                RemoteControlCalibrationCommands {
                                    id: calibrationCommands
                                    controller: configController
                                }
                            }
                        }

                        QGCGroupBoxTab {
                            title: qsTr("Buttons")
                            buttonObjectName: "joystick_buttonsTab"

                            Loader {
                                Layout.fillWidth: true
                                enabled: !configController.calibrating
                                sourceComponent: _joystick ? buttonsComponent : null
                            }
                        }

                        QGCGroupBoxTab {
                            title: qsTr("Settings")
                            buttonObjectName: "joystick_settingsTab"

                            Loader {
                                Layout.fillWidth: true
                                enabled: !configController.calibrating
                                sourceComponent: _joystick ? settingsComponent : null
                            }
                        }

                        QGCGroupBoxTab {
                            title: qsTr("Advanced")
                            buttonObjectName: "joystick_advancedTab"

                            Loader {
                                Layout.fillWidth: true
                                enabled: !configController.calibrating
                                sourceComponent: _joystick ? advancedSettingsComponent : null
                            }
                        }
                    }

                    Component {
                        id: buttonsComponent

                        JoystickComponentButtons {
                            joystick: _joystick
                            controller: configController
                        }
                    }

                    Component {
                        id: settingsComponent

                        JoystickComponentSettings {
                            joystick: _joystick
                        }
                    }

                    Component {
                        id: advancedSettingsComponent

                        JoystickComponentAdvancedSettings {
                            joystick: _joystick
                        }
                    }

                    ConfigGroupHeader { text: qsTr("Monitor") }

                    QGCCaptionCell {
                        Layout.fillWidth: true
                        caption: qsTr("Channels")

                        RemoteControlChannelMonitor {
                            id: channelMonitor
                            Layout.fillWidth: true
                            showHeading: false
                            twoColumn: true
                            barColor: qgcPal.windowInset
                            channelCount: configController.channelCount
                            channelValueMin: configController.channelValueMin
                            channelValueMax: configController.channelValueMax

                            Connections {
                                target: configController

                                function onRawChannelValueChanged(channel, channelValue) {
                                    channelMonitor.rawChannelValueChanged(channel, channelValue)
                                }
                            }
                        }
                    }

                    QGCCaptionCell {
                        Layout.fillWidth: true
                        caption: qsTr("Buttons")
                        visible: !!_joystick

                        Loader {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0
                            sourceComponent: _joystick ? buttonMonitorComponent : null
                        }
                    }

                    Component {
                        id: buttonMonitorComponent

                        JoystickComponentButtonMonitor { }
                    }
                }
            }
        }
    }

    Component {
        id: noJoysticksComponent
        QGCLabel {
            width: availableWidth
            height: availableHeight
            text: qsTr("No joysticks or gamepads detected.")
            wrapMode: Text.WordWrap
        }
    }
}
