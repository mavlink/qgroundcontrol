import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

import QGroundControl
import QGroundControl.Controls

SetupPage {
    id:             motorPage
    pageComponent:  pageComponent

    property bool userLetterMotorIndices: false
    /// Shown below the motor test controls
    property Component extraContent
    /// false: the per-motor and All buttons are disabled
    property bool motorTestButtonsEnabled: true
    /// true: the safety switch is on
    property bool motorsEnabled: false
    /// Throttle slider value, rounded as the slider displays it
    property int throttlePercent: 0
    /// true: a motor test started from the buttons may still be running on the vehicle
    readonly property bool motorTestActive: vehicleComponent ? vehicleComponent.motorTestActive : false

    /// The Stop button was pressed or the safety switch was turned off
    signal motorsStopped()

    readonly property int _barHeight:           10
    readonly property int _barWidth:            5
    readonly property int _sliderWidth:         15
    readonly property int _motorTimeoutSecs:    3

    function _motorTestStarted(throttle) {
        if (throttle > 0 && vehicleComponent) {
            vehicleComponent.motorTestStarted(_motorTimeoutSecs)
        }
    }

    function motorIndexToString(motorIndex) {
        let asciiA = 65;
        if (userLetterMotorIndices) {
            return String.fromCharCode(asciiA + motorIndex);
        } else {
            return motorIndex + 1;
        }
    }

    FactPanelController {
        id: controller
    }

    Component {
        id: pageComponent

        Column {
            spacing: ScreenTools.defaultFontPixelHeight

            QGCLabel {
                text:       qsTr("Warning: Unable to determine motor count")
                color:      qgcPal.warningText
                visible:    controller.vehicle.motorCount == -1
            }

            Row {
                id:         motorSlider
                enabled:    safetySwitch.checked
                spacing:    ScreenTools.defaultFontPixelWidth * 4

                ValueSlider {
                    id:                 sliderThrottle
                    objectName:         "motorSetup_throttleSlider"
                    width:              motorButtons.width
                    label:              qsTr("Throttle")
                    from:               0
                    to:                 100
                    majorTickStepSize:  5
                    decimalPlaces: 0
                    unitsString: qsTr("%")
                }
            } // Row

            QGCLabel {
                anchors.left:   parent.left
                anchors.right:  parent.right
                wrapMode:       Text.WordWrap
                text:           qsTr("Make sure you remove all props.")
            }

            Row {
                id:         motorButtons
                enabled:    safetySwitch.checked
                spacing:    ScreenTools.defaultFontPixelWidth * 4

                Repeater {
                    id:         buttonRepeater
                    model:      controller.vehicle.motorCount === -1 ? 8 : controller.vehicle.motorCount

                    QGCButton {
                        id:         button
                        objectName: "motorSetup_motorButton" + index
                        anchors.verticalCenter:     parent.verticalCenter
                        text:       motorIndexToString(index)
                        enabled:    motorPage.motorTestButtonsEnabled
                        onClicked:  {
                            controller.vehicle.motorTest(index + 1, sliderThrottle.value, sliderThrottle.value === 0 ? 0 : _motorTimeoutSecs, true)
                            motorPage._motorTestStarted(sliderThrottle.value)
                        }
                    }
                } // Repeater

                QGCButton {
                    id:         allButton
                    objectName: "motorSetup_allButton"
                    text:       qsTr("All")
                    enabled:    motorPage.motorTestButtonsEnabled
                    onClicked:  {
                        for (var motorIndex=0; motorIndex<buttonRepeater.count; motorIndex++) {
                            controller.vehicle.motorTest(motorIndex + 1, sliderThrottle.value, sliderThrottle.value === 0 ? 0 : _motorTimeoutSecs, true)
                        }
                        motorPage._motorTestStarted(sliderThrottle.value)
                    }
                }

                QGCButton {
                    id:         allStopButton
                    objectName: "motorSetup_stopButton"
                    text:       qsTr("Stop")
                    onClicked:  {
                        if (vehicleComponent) {
                            vehicleComponent.motorTestStopped()
                        }
                        motorPage.motorsStopped()
                        for (var motorIndex=0; motorIndex<buttonRepeater.count; motorIndex++) {
                            controller.vehicle.motorTest(motorIndex + 1, 0, 0, true)
                        }
                    }
                }
            } // Row

            Row {
                spacing: ScreenTools.defaultFontPixelWidth

                Switch {
                    id:         safetySwitch
                    objectName: "motorSetup_safetySwitch"
                    onClicked: {
                        if (!checked) {
                            motorPage.motorsStopped()
                            sliderThrottle.setValue(0);
                        }
                    }
                }

                QGCLabel {
                    anchors.verticalCenter:     parent.verticalCenter
                    color:  qgcPal.warningText
                    text:   safetySwitch.checked ? qsTr("Careful : Motors are enabled") : qsTr("Propellers are removed - Enable slider and motors")
                }
            } // Row

            Loader {
                sourceComponent:    motorPage.extraContent
                visible:            item !== null
            }

            Binding {
                target:     motorPage
                property:   "motorsEnabled"
                value:      safetySwitch.checked
            }

            Binding {
                target:     motorPage
                property:   "throttlePercent"
                value:      Math.round(sliderThrottle.value)
            }
        } // Column
    } // Component
} // SetupPage
