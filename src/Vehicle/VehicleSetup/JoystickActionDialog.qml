import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Picks a joystick button action from a grouped list. Clicking an action selects it and closes the dialog.
QGCPopupDialog {
    id: root

    /// List of { heading: string, actions: string[] }
    required property var actionGroups
    property string currentAction

    readonly property real _spacing: ScreenTools.defaultFontPixelWidth

    signal actionSelected(string action)

    title: qsTr("Select Action")
    buttons: Dialog.Cancel

    QGCPalette { id: qgcPal }

    ColumnLayout {
        width: Math.min(root.maxContentAvailableWidth - root._spacing, ScreenTools.defaultFontPixelWidth * 125)
        spacing: ScreenTools.defaultFontPixelHeight / 2

        Repeater {
            model: root.actionGroups

            QGCGroupBox {
                id: groupBox

                required property var modelData

                heading: modelData.heading

                Flow {
                    Layout.fillWidth: true

                    Repeater {
                        model: groupBox.modelData.actions

                        AbstractButton {
                            id: actionButton

                            required property string modelData

                            objectName: "joystickActionDialog_" + modelData
                            // Makes the touch target larger than the pill, and spaces the pills
                            horizontalPadding: root._spacing / 2
                            verticalPadding: root._spacing
                            hoverEnabled: !ScreenTools.isMobile
                            text: modelData
                            checked: modelData === root.currentAction

                            contentItem: QGCChip {
                                text: actionButton.text
                                textColor: actionButton.checked || actionButton.down || actionButton.hovered ? qgcPal.accent : qgcPal.textPrimary
                                color: actionButton.checked || actionButton.down ? qgcPal.accentSubtle : "transparent"
                            }

                            onClicked: {
                                root.actionSelected(modelData)
                                root.close()
                            }
                        }
                    }
                }
            }
        }
    }
}
