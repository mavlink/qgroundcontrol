pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FactControls
import QGroundControl.GPS

GPSFactField {
    id: comboField
    property alias comboBox: combo
    FactComboBox {
        id: combo
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        fact: comboField.fact
    }
}
