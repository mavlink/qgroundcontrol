import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

ColumnLayout {
    id: root

    property var _commands: []

    function _reload() {
        _commands = joystickManager.commandActions
    }

    function _update(index, key, value) {
        const commands = _commands.map(command => Object.assign({}, command))
        commands[index][key] = value
        joystickManager.commandActions = commands
    }

    function _remove(index) {
        const commands = _commands.slice()
        commands.splice(index, 1)
        joystickManager.commandActions = commands
    }

    function _add() {
        const names = _commands.map(command => command.name)
        let number = 1
        while (names.includes(qsTr("Command %1").arg(number))) {
            number++
        }
        const commands = _commands.slice()
        commands.push({ "name": qsTr("Command %1").arg(number), "command": "" })
        joystickManager.commandActions = commands
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2
    visible: joystickManager.commandActionsSupported

    QGCLabel { text: qsTr("Commands") }

    QGCLabel {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pointSize: ScreenTools.smallFontPointSize
        text: qsTr("Shell commands run on this computer when an assigned button is pressed, for example " +
                   "curl -X PUT \"https://device:port/flash?state=on\". Assign them to buttons as " +
                   "\"Command: <name>\" actions. Renaming a command requires assigning its buttons again.")
    }

    Repeater {
        model: root._commands

        RowLayout {
            required property var modelData
            required property int index

            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelWidth

            QGCTextField {
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 16
                text: modelData.name
                placeholderText: qsTr("Name")

                onEditingFinished: {
                    if (text !== modelData.name) {
                        root._update(index, "name", text)
                    }
                }
            }

            QGCTextField {
                Layout.fillWidth: true
                text: modelData.command
                placeholderText: qsTr("Command line")

                onEditingFinished: {
                    if (text !== modelData.command) {
                        root._update(index, "command", text)
                    }
                }
            }

            QGCButton {
                text: qsTr("Remove")

                onClicked: root._remove(index)
            }
        }
    }

    QGCButton {
        text: qsTr("Add Command")

        onClicked: root._add()
    }

    Connections {
        target: joystickManager

        function onCommandActionsChanged() {
            root._reload()
        }
    }

    Component.onCompleted: _reload()
}
