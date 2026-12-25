import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

ColumnLayout {
    id: root

    property var _commands: []

    readonly property var _typeNames: [qsTr("REST"), qsTr("Shell")]
    readonly property var _types: ["rest", "shell"]
    readonly property var _methods: ["GET", "POST", "PUT", "PATCH", "DELETE", "HEAD"]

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
        commands.push({ "name": qsTr("Command %1").arg(number), "type": "rest", "method": "GET" })
        joystickManager.commandActions = commands
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2

    QGCPalette { id: qgcPal }

    QGCLabel { text: qsTr("Commands") }

    QGCLabel {
        Layout.fillWidth: true
        Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 60
        wrapMode: Text.WordWrap
        font.pointSize: ScreenTools.smallFontPointSize
        text: qsTr("Commands run when an assigned button is pressed. REST commands send an HTTP request and work on " +
                   "every platform; Insecure accepts invalid TLS certificates. Shell commands run a command line on " +
                   "this computer (not on Android or iOS). Assign them to buttons as \"Command: <name>\" actions. " +
                   "Renaming a command requires assigning its buttons again.")
    }

    Repeater {
        model: root._commands

        ColumnLayout {
            required property var modelData
            required property int index

            readonly property bool _isRest: modelData.type === "rest"

            Layout.fillWidth: true
            spacing: ScreenTools.defaultFontPixelHeight / 4

            RowLayout {
                Layout.fillWidth: true
                spacing: ScreenTools.defaultFontPixelWidth

                QGCTextField {
                    objectName: "joystickCommands_name_" + index
                    Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 16
                    text: modelData.name
                    placeholderText: qsTr("Name")

                    onEditingFinished: {
                        const name = text.trim()
                        if (name === modelData.name) {
                            text = modelData.name
                            return
                        }
                        // The command list drops empty and duplicate names, which would delete this command
                        if (name === "" || root._commands.some((command, commandIndex) => commandIndex !== index && command.name === name)) {
                            text = modelData.name
                            return
                        }
                        root._update(index, "name", name)
                    }
                }

                QGCComboBox {
                    objectName: "joystickCommands_type_" + index
                    model: root._typeNames
                    currentIndex: root._types.indexOf(modelData.type)

                    onActivated: (typeIndex) => root._update(index, "type", root._types[typeIndex])
                }

                QGCTextField {
                    objectName: "joystickCommands_command_" + index
                    Layout.fillWidth: true
                    visible: !_isRest
                    text: modelData.command
                    placeholderText: qsTr("Command line")

                    onEditingFinished: {
                        if (text !== modelData.command) {
                            root._update(index, "command", text)
                        }
                    }
                }

                QGCComboBox {
                    objectName: "joystickCommands_method_" + index
                    visible: _isRest
                    model: root._methods
                    currentIndex: root._methods.indexOf(modelData.method)

                    onActivated: (methodIndex) => root._update(index, "method", root._methods[methodIndex])
                }

                QGCTextField {
                    objectName: "joystickCommands_url_" + index
                    Layout.fillWidth: true
                    visible: _isRest
                    text: modelData.url
                    placeholderText: qsTr("URL, for example https://device:port/flash?state=on")

                    onEditingFinished: {
                        if (text !== modelData.url) {
                            root._update(index, "url", text)
                        }
                    }
                }

                QGCCheckBox {
                    objectName: "joystickCommands_insecure_" + index
                    visible: _isRest
                    text: qsTr("Insecure")
                    checked: modelData.insecure

                    onClicked: root._update(index, "insecure", checked)
                }

                QGCButton {
                    objectName: "joystickCommands_remove_" + index
                    text: qsTr("Remove")

                    onClicked: root._remove(index)
                }
            }

            QGCLabel {
                objectName: "joystickCommands_shellUnsupported_" + index
                visible: !_isRest && !joystickManager.shellCommandsSupported
                font.pointSize: ScreenTools.smallFontPointSize
                text: qsTr("Shell commands are not supported on this platform.")
            }

            TextArea {
                objectName: "joystickCommands_headers_" + index
                Layout.fillWidth: true
                visible: _isRest
                text: modelData.headers
                placeholderText: qsTr("Extra headers, one \"Name: value\" per line (optional)")
                color: qgcPal.textPrimary
                placeholderTextColor: qgcPal.textSecondary
                font.pointSize: ScreenTools.defaultFontPointSize
                wrapMode: TextEdit.NoWrap

                background: Rectangle {
                    border.width: 1
                    border.color: parent.activeFocus ? qgcPal.accent : qgcPal.borderSubtle
                    radius: ScreenTools.defaultBorderRadius
                    color: qgcPal.windowInset
                }

                onEditingFinished: {
                    if (text !== modelData.headers) {
                        root._update(index, "headers", text)
                    }
                }
            }

            QGCTextField {
                objectName: "joystickCommands_body_" + index
                Layout.fillWidth: true
                visible: _isRest
                text: modelData.body
                placeholderText: qsTr("Body (optional)")

                onEditingFinished: {
                    if (text !== modelData.body) {
                        root._update(index, "body", text)
                    }
                }
            }
        }
    }

    QGCButton {
        objectName: "joystickCommands_add"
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
