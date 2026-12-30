import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls
import QGroundControl.VehicleSetup
import QGroundControl.FactControls

ColumnLayout {
    id: root

    required property var joystick
    required property var controller

    property int _maxButtons: 64
    readonly property var _selectableActions: joystick.assignableActionTitles.filter(
        (actionTitle) => actionTitle !== joystick.buttonActionNone)
    property var _unassignedButtons: []
    property int _detectTimeoutMsecs: 5000
    readonly property int _newAssignment: -1 ///< Button index which stands for the Add row
    property string _newAction
    // The selected action can go away, for example a flight mode when the vehicle changes
    readonly property bool _newActionValid: _selectableActions.includes(_newAction)

    function _actionCanRepeat(actionTitle) {
        const assignableActions = joystick.assignableActions
        for (let i = 0; i < assignableActions.count; i++) {
            const assignableAction = assignableActions.get(i)
            if (assignableAction.action === actionTitle) {
                return assignableAction.canRepeat
            }
        }
        return false
    }

    function _actionGroups() {
        const groups = []
        const assignableActions = joystick.assignableActions
        for (let i = 0; i < assignableActions.count; i++) {
            const assignableAction = assignableActions.get(i)
            if (assignableAction.action === joystick.buttonActionNone) {
                continue
            }
            const group = groups.find((existingGroup) => existingGroup.heading === assignableAction.group)
            if (group) {
                group.actions.push(assignableAction.action)
            } else {
                groups.push({ "heading": assignableAction.group, "actions": [assignableAction.action] })
            }
        }
        return groups
    }

    function _openActionDialog(currentAction, buttonIndex) {
        actionDialogFactory.open({ actionGroups: _actionGroups(), currentAction: currentAction, buttonIndex: buttonIndex })
    }

    // Updates the rows in place rather than rebuilding the model, so the row being edited is not destroyed
    // while its own check box is still handling the edit.
    function _syncAssignments() {
        const buttonActions = joystick.buttonActions
        const unassignedButtons = []
        let row = 0
        for (let buttonIndex = 0; buttonIndex < buttonActions.length; buttonIndex++) {
            const rowIsForButton = row < assignedButtonModel.count
                                   && assignedButtonModel.get(row).buttonIndex === buttonIndex
            if (buttonActions[buttonIndex] === joystick.buttonActionNone) {
                if (joystick.hasButton(buttonIndex)) {
                    unassignedButtons.push(buttonIndex)
                }
                if (rowIsForButton) {
                    assignedButtonModel.remove(row)
                }
                continue
            }
            const assignment = {
                "buttonIndex": buttonIndex,
                "buttonLabel": joystick.buttonLabelForType(buttonIndex),
                "buttonAction": buttonActions[buttonIndex],
                "repeat": joystick.getButtonRepeat(buttonIndex)
            }
            if (rowIsForButton) {
                assignedButtonModel.set(row, assignment)
            } else {
                assignedButtonModel.insert(row, assignment)
            }
            row++
        }
        // Left over from a previous joystick which had more buttons
        if (assignedButtonModel.count > row) {
            assignedButtonModel.remove(row, assignedButtonModel.count - row)
        }
        // The combo goes back to its first entry when its list changes
        const pickedButton = _unassignedButtons[newButtonCombo.currentIndex]
        _unassignedButtons = unassignedButtons
        const pickedIndex = unassignedButtons.indexOf(pickedButton)
        if (pickedIndex >= 0) {
            newButtonCombo.currentIndex = pickedIndex
        }
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2

    onJoystickChanged: {
        detectButton.checked = false
        _syncAssignments()
    }

    ListModel {
        id: assignedButtonModel
    }

    QGCPopupDialogFactory {
        id: actionDialogFactory
        dialogComponent: actionDialogComponent
    }

    Component {
        id: actionDialogComponent

        JoystickActionDialog {
            property int buttonIndex

            onActionSelected: (action) => {
                if (buttonIndex === root._newAssignment) {
                    root._newAction = action
                } else {
                    root.joystick.setButtonAction(buttonIndex, action)
                }
            }
        }
    }

    ConfigRow {
        title: qsTr("Assign Button")
        active: true

        ConfigNote {
            text: qsTr("Multiple buttons that have the same action must be pressed simultaneously to invoke the action.")
        }

        cellsData: QGCCaptionCell {
            RowLayout {
                spacing: ScreenTools.defaultFontPixelWidth

                QGCButton {
                    id: detectButton
                    objectName: "joystickButtons_detectButton"
                    text: qsTr("Detect")
                    checkable: true

                    Timer {
                        interval: root._detectTimeoutMsecs
                        running: detectButton.checked
                        onTriggered: detectButton.checked = false
                    }
                }

                QGCComboBox {
                    id: newButtonCombo
                    objectName: "joystickButtons_newButtonCombo"
                    model: root._unassignedButtons.map((buttonIndex) => root.joystick.buttonLabelForType(buttonIndex))
                    sizeToContents: true
                }

                QGCButton {
                    objectName: "joystickButtons_newActionButton"
                    text: root._newActionValid ? root._newAction : qsTr("Select Action...")

                    onClicked: root._openActionDialog(root._newAction, root._newAssignment)
                }

                QGCButton {
                    objectName: "joystickButtons_addButton"
                    text: qsTr("Add")
                    enabled: newButtonCombo.currentIndex >= 0 && root._newActionValid

                    onClicked: {
                        const buttonIndex = root._unassignedButtons[newButtonCombo.currentIndex]
                        root.joystick.setButtonAction(buttonIndex, root._newAction)
                    }
                }
            }
        }
    }

    ConfigRow {
        title: qsTr("Assigned Buttons")
        active: true
        showSeparator: true
        visible: assignedButtonModel.count > 0

        cellsData: QGCCaptionCell {
            Repeater {
                model: assignedButtonModel

                RowLayout {
                    id: assignmentRow

                    required property int buttonIndex
                    required property string buttonLabel
                    required property string buttonAction
                    required property bool repeat

                    objectName: "joystickButtons_assignmentRow"
                    spacing: ScreenTools.defaultFontPixelWidth

                    QGCButton {
                        objectName: "joystickButtons_deleteButton"
                        Layout.preferredWidth: implicitHeight
                        leftPadding: topPadding
                        rightPadding: topPadding
                        iconSource: "/res/TrashCan.svg"
                        Accessible.name: qsTr("Delete")

                        onClicked: root.joystick.setButtonAction(assignmentRow.buttonIndex, root.joystick.buttonActionNone)
                    }

                    QGCLabel {
                        Layout.preferredWidth: Math.max(implicitWidth, ScreenTools.defaultFontPixelWidth * 18)
                        text: assignmentRow.buttonLabel
                    }

                    QGCButton {
                        objectName: "joystickButtons_actionButton"
                        Layout.preferredWidth: Math.max(implicitWidth, ScreenTools.defaultFontPixelWidth * 28)
                        text: assignmentRow.buttonAction

                        onClicked: root._openActionDialog(assignmentRow.buttonAction, assignmentRow.buttonIndex)
                    }

                    QGCCheckBox {
                        objectName: "joystickButtons_repeatCheckBox"
                        text: qsTr("Repeat")
                        checked: assignmentRow.repeat
                        visible: root._actionCanRepeat(assignmentRow.buttonAction)

                        onClicked: {
                            root.joystick.setButtonRepeat(assignmentRow.buttonIndex, checked)
                            root._syncAssignments()
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: root.joystick

        function onButtonActionsChanged() {
            root._syncAssignments()
        }

        function onRawButtonPressedChanged(index, pressed) {
            if (!detectButton.checked || !pressed) {
                return
            }
            // Keep waiting on buttons which can't be added: already assigned, or a duplicate of another button
            const comboIndex = root._unassignedButtons.indexOf(index)
            if (comboIndex >= 0) {
                newButtonCombo.currentIndex = comboIndex
                detectButton.checked = false
            }
        }
    }

    Component.onCompleted: _syncAssignments()

    /*Column {
        id:         buttonCol
        Layout.fillWidth: true
        visible:    globals.activeVehicle.supports.jsButton
        spacing:    ScreenTools.defaultFontPixelHeight / 3

        Row {
            spacing: ScreenTools.defaultFontPixelWidth
            QGCLabel {
                horizontalAlignment: Text.AlignHCenter
                width: ScreenTools.defaultFontPixelHeight * 1.5
                text: qsTr("#")
            }
            QGCLabel {
                width: ScreenTools.defaultFontPixelWidth * 26
                text: qsTr("Function: ")
            }
            QGCLabel {
                width: ScreenTools.defaultFontPixelWidth * 26
                visible: globals.activeVehicle.supports.jsButton
                text: qsTr("Shift Function: ")
            }
        }
        Repeater {
            id: jsButtonActionRepeater
            model: joystick ? Math.min(joystick.buttonCount, _maxButtons) : 0

            Row {
                spacing: ScreenTools.defaultFontPixelWidth
                visible: globals.activeVehicle.supports.jsButton
                property var parameterName: `BTN${index}_FUNCTION`
                property var parameterShiftName: `BTN${index}_SFUNCTION`
                property bool hasFirmwareSupport: controller.parameterExists(-1, parameterName)

                property bool pressed
                property var currentAssignableAction: joystick ? joystick.assignableActions.get(buttonActionCombo.currentIndex) : null

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: ScreenTools.defaultFontPixelHeight * 1.5
                    height: width
                    border.width: 1
                    border.color: qgcPal.textPrimary
                    color: pressed ? qgcPal.accent : qgcPal.windowCard


                    QGCLabel {
                        anchors.fill: parent
                        color: pressed ? qgcPal.accentText : qgcPal.textPrimary
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: modelData
                    }
                }

                QGCComboBox {
                    id: buttonActionCombo
                    width: ScreenTools.defaultFontPixelWidth * 26
                    property Fact fact: controller.parameterExists(-1, parameterName) ? controller.getParameterFact(-1, parameterName) : null
                    property Fact fact_shift: controller.parameterExists(-1, parameterShiftName) ? controller.getParameterFact(-1, parameterShiftName) : null
                    property var factOptions: fact ? fact.enumStrings : [];
                    property var qgcActions: joystick.assignableActionTitles.filter(
                        function (s) {
                            return [
                                s.includes("Camera"),
                                s.includes("Stream"),
                                s.includes("Stream"),
                                s.includes("Zoom"),
                                s.includes("Gimbal"),
                                s.includes("No Action")
                            ].some(Boolean)
                        }
                    )

                    model: [...qgcActions, ...factOptions]
                    property var isFwAction: currentIndex >= qgcActions.length
                    sizeToContents: true

                    function _findCurrentButtonAction() {
                        // Find the index in the dropdown of the current action, checks FW and QGC actions
                        if (joystick) {
                            if (fact && fact.value > 0) {
                                // This is a firmware function
                                currentIndex = qgcActions.length + fact.enumIndex
                                // For sanity reasons, make sure qgc is set to "no action" if the firmware is set to do something
                                joystick.setButtonAction(modelData, "No Action")
                            } else {
                                // If there is not firmware function, check QGC ones
                                currentIndex = find(joystick.buttonActions[modelData])
                            }
                        }
                    }

                    Component.onCompleted: _findCurrentButtonAction()
                    onModelChanged: _findCurrentButtonAction()
                    onActivated: function (optionIndex) {
                        var func = textAt(optionIndex)
                        if (factOptions.indexOf(func) > -1) {
                            // This is a FW action, set parameter to the action and set QGC's handler to No Action
                            fact.enumStringValue = func
                            joystick.setButtonAction(modelData, "No Action")
                        } else {
                            // This is a QGC action, set parameters to Disabled and QGC to the desired action
                            joystick.setButtonAction(modelData, func)
                            fact.value = 0
                            fact_shift.value = 0
                        }
                    }
                }
                QGCCheckBox {
                    id: repeatCheck
                    text: qsTr("Repeat")
                    enabled: currentAssignableAction && joystick.calibrated && currentAssignableAction.canRepeat
                    visible: !globals.activeVehicle.supports.jsButton

                    onClicked: {
                        joystick.setButtonRepeat(modelData, checked)
                    }
                    Component.onCompleted: {
                        if (joystick) {
                            checked = joystick.getButtonRepeat(modelData)
                        }
                    }
                    anchors.verticalCenter: parent.verticalCenter
                }
                Item {
                    width: ScreenTools.defaultFontPixelWidth * 2
                    height: 1
                }

                FactComboBox {
                    id: shiftJSButtonActionCombo
                    width: ScreenTools.defaultFontPixelWidth * 26
                    fact: controller.parameterExists(-1, parameterShiftName) ? controller.getParameterFact(-1, parameterShiftName) : null;
                    indexModel: false
                    visible: buttonActionCombo.isFwAction
                    sizeToContents: true
                }

                QGCLabel {
                    text: qsTr("QGC functions do not support shift actions")
                    width: ScreenTools.defaultFontPixelWidth * 15
                    visible: hasFirmwareSupport && !buttonActionCombo.isFwAction
                    anchors.verticalCenter: parent.verticalCenter
                }
                QGCLabel {
                    text: qsTr("No firmware support")
                    width: ScreenTools.defaultFontPixelWidth * 15
                    visible: !hasFirmwareSupport
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }*/
}
