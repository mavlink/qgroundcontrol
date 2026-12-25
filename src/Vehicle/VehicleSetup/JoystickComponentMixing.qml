import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

ColumnLayout {
    id: root

    required property var joystick

    property int _function: functionCombo.currentIndex
    property var _inputs: []
    property real _previewValue: 0

    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    readonly property var _axisNames: {
        const names = []
        for (let axis = 0; axis < joystick.axisCount; axis++) {
            const label = joystick.axisLabel(axis)
            names.push(label ? qsTr("Axis %1 (%2)").arg(axis).arg(label) : qsTr("Axis %1").arg(axis))
        }
        return names
    }

    function _reload() {
        _inputs = joystick.axisMixInputs(_function)
    }

    function _updateInput(index, key, value) {
        const inputs = _inputs.map(input => Object.assign({}, input))
        inputs[index][key] = value
        joystick.setAxisMixInputs(_function, inputs)
    }

    function _removeInput(index) {
        const inputs = _inputs.slice()
        inputs.splice(index, 1)
        joystick.setAxisMixInputs(_function, inputs)
    }

    function _addInput() {
        const inputs = _inputs.slice()
        inputs.push({ "axis": 0, "weight": 1, "inverted": false })
        joystick.setAxisMixInputs(_function, inputs)
    }

    spacing: _margins

    QGCLabel {
        Layout.fillWidth: true
        Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 60
        wrapMode: Text.WordWrap
        text: qsTr("Mix several calibrated axes into one output. When an output has mix inputs, it uses their " +
                   "weighted sum (limited to -100% to 100%) instead of its stick calibration axis. One-sided axes " +
                   "such as pedals go from 0 to 100%, the others from -100% to 100%.")
    }

    RowLayout {
        spacing: ScreenTools.defaultFontPixelWidth

        QGCLabel { text: qsTr("Output") }

        QGCComboBox {
            id: functionCombo
            objectName: "joystickMixing_output"
            sizeToContents: true
            model: joystick.axisMixFunctionNames

            onActivated: root._reload()
        }
    }

    Repeater {
        model: root._inputs

        RowLayout {
            required property var modelData
            required property int index

            spacing: ScreenTools.defaultFontPixelWidth

            QGCComboBox {
                objectName: "joystickMixing_axis_" + index
                sizeToContents: true
                model: root._axisNames
                currentIndex: modelData.axis

                onActivated: (axisIndex) => root._updateInput(index, "axis", axisIndex)
            }

            QGCTextField {
                objectName: "joystickMixing_weight_" + index
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 10
                text: Math.round(modelData.weight * 100)
                numericValuesOnly: true
                showUnits: true
                unitsLabel: "%"

                onEditingFinished: root._updateInput(index, "weight", Number(text) / 100)
            }

            QGCCheckBox {
                objectName: "joystickMixing_invert_" + index
                text: qsTr("Invert")
                checked: modelData.inverted

                onClicked: root._updateInput(index, "inverted", checked)
            }

            QGCButton {
                objectName: "joystickMixing_remove_" + index
                text: qsTr("Remove")

                onClicked: root._removeInput(index)
            }
        }
    }

    RowLayout {
        spacing: ScreenTools.defaultFontPixelWidth

        QGCButton {
            objectName: "joystickMixing_addInput"
            text: qsTr("Add Input")
            enabled: joystick.axisCount > 0

            onClicked: root._addInput()
        }

        QGCLabel {
            objectName: "joystickMixing_outputValue"
            text: qsTr("Output value: %1%").arg(Math.round(root._previewValue * 100))
            visible: root._inputs.length > 0
        }
    }

    Connections {
        target: root.joystick

        function onAxisMixesChanged() {
            root._reload()
        }

        function onRawChannelValuesChanged(channelValues) {
            root._previewValue = root.joystick.axisMixPreview(root._function, channelValues)
        }
    }

    Component.onCompleted: _reload()
}
