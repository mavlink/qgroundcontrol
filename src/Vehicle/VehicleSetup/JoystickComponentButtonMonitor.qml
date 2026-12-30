import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VehicleSetup
import QGroundControl.FactControls

Flow {
    spacing: ScreenTools.defaultFontPixelWidth / 2

    property var _joystick: joystickManager.activeJoystick

    QGCPalette { id: qgcPal }

    Connections {
        target: _joystick

        function onRawButtonPressedChanged(index, pressed) {
            if (buttonRepeater.itemAt(index)) {
                buttonRepeater.itemAt(index).pressed = pressed
            }
        }
    }

    Repeater {
        id: buttonRepeater
        model: _joystick.buttonCount

        QGCChip {
            property bool pressed

            visible: _joystick.hasButton(index)
            text: _joystick.buttonLabelForType(index)
            textColor: pressed ? qgcPal.accentText : qgcPal.textPrimary
            color: pressed ? qgcPal.accent : "transparent"
            border.color: pressed ? qgcPal.accent : textColor
        }
    }
}
