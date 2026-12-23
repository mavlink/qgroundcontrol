pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.FactControls
import QGroundControl.GPS

GPSFactField {
    id: switchField
    property alias toggle: slider
    FactCheckBoxSlider {
        id: slider
        text: ""
        Accessible.name: switchField.fact.label
        fact: switchField.fact
    }
}
