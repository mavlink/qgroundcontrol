import QtQuick

import QGroundControl
import QGroundControl.Controls

QGCLabel {
    property bool showUnits:    true
    property Fact fact:         Fact { }

    text: fact.valueString + (showUnits ? " " + fact.units : "")
}
