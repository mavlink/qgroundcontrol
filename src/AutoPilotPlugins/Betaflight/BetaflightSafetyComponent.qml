import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

SetupPage {
    id: safetyPage

    readonly property real _comboWidth: ScreenTools.defaultFontPixelWidth * 20

    function _fact(name) {
        return controller.getParameterFact(-1, name, false)
    }

    pageComponent: safetyPageComponent

    FactPanelController {
        id: controller
    }

    Component {
        id: safetyPageComponent

        ColumnLayout {
            width: availableWidth
            spacing: _margins

            QGCGroupBox {
                Layout.fillWidth: false
                heading: qsTr("Ground Station Loss")
                visible: controller.parameterExists(-1, "GCS_FS_ACTION")

                ColumnLayout {
                    spacing: _margins

                    LabelledFactComboBox {
                        label: qsTr("Action")
                        fact: safetyPage._fact("GCS_FS_ACTION")
                        indexModel: false
                        comboBoxPreferredWidth: safetyPage._comboWidth
                    }

                    LabelledFactTextField {
                        label: qsTr("Timeout")
                        fact: safetyPage._fact("GCS_FS_TIMEOUT")
                        visible: fact !== null
                    }
                }
            }

            QGCGroupBox {
                Layout.fillWidth: false
                heading: qsTr("Autopilot")
                visible: controller.parameterExists(-1, "AP_RX_LOSS")

                ColumnLayout {
                    spacing: _margins

                    LabelledFactComboBox {
                        label: qsTr("Link loss")
                        fact: safetyPage._fact("AP_RX_LOSS")
                        indexModel: false
                        comboBoxPreferredWidth: safetyPage._comboWidth
                    }

                    LabelledFactTextField {
                        label: qsTr("Landing altitude")
                        fact: safetyPage._fact("AP_LAND_ALT")
                        visible: fact !== null
                    }

                    LabelledFactTextField {
                        label: qsTr("Landing descent rate")
                        fact: safetyPage._fact("AP_LAND_RATE")
                        visible: fact !== null
                    }

                    LabelledFactTextField {
                        label: qsTr("Maximum distance from home")
                        fact: safetyPage._fact("AP_MAX_DIST")
                        visible: fact !== null
                    }

                    LabelledFactComboBox {
                        label: qsTr("Geofence action")
                        fact: safetyPage._fact("AP_FENCE_ACTION")
                        indexModel: false
                        comboBoxPreferredWidth: safetyPage._comboWidth
                        visible: fact !== null
                    }
                }
            }
        }
    }
}
