import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// A setting on the Camera tab, mostly from the camera's MAVLink camera definition, with the control that suits its type
RowLayout {
    id: root

    required property Fact fact
    property real controlWidth: 0

    /// With more steps than this a slider can't pick out a value: its handle has about 100 pixels to travel
    readonly property int _maxSliderSteps: 200
    readonly property bool _isBool: fact.typeIsBool
    readonly property bool _isCombo: !_isBool && fact.enumStrings.length > 0
    readonly property bool _isSlider: !_isBool && !_isCombo && !isNaN(fact.increment) && (fact.max - fact.min) / fact.increment <= _maxSliderSteps
    readonly property bool _isEdit: !_isBool && !_isCombo && !_isSlider

    Layout.fillWidth: true
    spacing: ScreenTools.defaultFontPixelWidth * 2

    QGCLabel {
        Layout.fillWidth: true
        Layout.minimumWidth: implicitWidth
        text: root._isSlider && root.fact.units !== "" ? qsTr("%1 (%2)").arg(root.fact.shortDescription).arg(root.fact.units) : root.fact.shortDescription
    }

    FactComboBox {
        objectName: "cameraSetting_comboBox_" + root.fact.name
        Layout.preferredWidth: Math.max(implicitWidth, root.controlWidth)
        sizeToContents: true
        fact: root.fact
        indexModel: false
        visible: root._isCombo
        enabled: !root.fact.readOnly
    }

    FactTextField {
        objectName: "cameraSetting_textField_" + root.fact.name
        Layout.preferredWidth: root.controlWidth
        fact: root.fact
        visible: root._isEdit
        enabled: !root.fact.readOnly
    }

    QGCSlider {
        id: slider
        objectName: "cameraSetting_slider_" + root.fact.name
        Layout.preferredWidth: root.controlWidth
        to: root.fact.max
        from: root.fact.min
        stepSize: root.fact.increment
        visible: root._isSlider
        enabled: !root.fact.readOnly
        live: false
        displayValue: true
        valueDecimalPlaces: root.fact.decimalPlaces

        property bool _followingFact: true

        // The slider limits the value to its range: that must not go to the camera
        function _followFact() {
            _followingFact = true
            value = root.fact.value
            _followingFact = false
        }

        onValueChanged: {
            if (!_followingFact) {
                root.fact.value = value
            }
        }

        Component.onCompleted: {
            if (root._isSlider) {
                _followFact()
            }
        }

        Connections {
            target: root._isSlider ? root.fact : null
            function onValueChanged() { slider._followFact() }
        }
    }

    QGCCheckBoxSlider {
        checked: root.fact.value
        visible: root._isBool
        enabled: !root.fact.readOnly
        onClicked: root.fact.value = checked ? 1 : 0
    }
}
