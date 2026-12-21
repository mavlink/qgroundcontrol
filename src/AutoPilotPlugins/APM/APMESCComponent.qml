import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

import "APMEscRows.js" as EscRows

APMConfigRowsPage {
    id: escPage

    objectNamePrefix: "esc"
    rowDefinitions: EscRows.escRows()
    showFilter: false
    footerComponent: factController.parameterExists(-1, "ESC_CALIBRATION") ? calibrationComponent : null

    Component {
        id: calibrationComponent

        ColumnLayout {
            spacing: ScreenTools.defaultFontPixelHeight * 0.5

            // ESC_CALIBRATION 3 calibrates every ESC at the next boot, then ArduPilot sets it back to 0
            readonly property Fact _escCalibration: escPage.factController.getParameterFact(-1, "ESC_CALIBRATION")
            readonly property bool _pending: _escCalibration.rawValue === 3

            QGCPalette {
                id: calibrationPal
            }

            ConfigGroupHeader {
                text: qsTr("Calibration")
            }

            QGCLabel {
                text: qsTr("WARNING: Remove props prior to calibration!")
                color: calibrationPal.warningText
            }

            RowLayout {
                spacing: ScreenTools.defaultFontPixelWidth * 2

                QGCButton {
                    objectName: "esc_calibrate"
                    Layout.alignment: Qt.AlignTop
                    text: qsTr("Calibrate")
                    enabled: _escCalibration.rawValue === 0
                    onClicked: _escCalibration.rawValue = 3
                }

                ColumnLayout {
                    enabled: _pending

                    QGCLabel {
                        text: _pending ? qsTr("Now perform these steps:") : qsTr("Click Calibrate to start, then:")
                    }

                    Repeater {
                        model: [
                            qsTr("Disconnect USB and battery so flight controller powers down"),
                            qsTr("Connect the battery"),
                            qsTr("The arming tone will be played (if the vehicle has a buzzer attached)"),
                            qsTr("If using a flight controller with a safety button press it until it displays solid red"),
                            qsTr("You will hear a musical tone then two beeps"),
                            qsTr("A few seconds later you should hear a number of beeps (one for each battery cell you're using)"),
                            qsTr("And finally a single long beep indicating the end points have been set and the ESC is calibrated"),
                            qsTr("Disconnect the battery and power up again normally")
                        ]

                        QGCLabel {
                            text: "- " + modelData

                            required property string modelData
                        }
                    }
                }
            }
        }
    }
}
