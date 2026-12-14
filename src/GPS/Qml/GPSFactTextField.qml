pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FactControls
import QGroundControl.GPS

GPSFactField {
    id: textField
    FactTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        fact: textField.fact
    }
}
