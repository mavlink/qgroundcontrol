import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Colored dot for a failsafe action's severity key, as ConfigRows.actionSeverity returns it
Rectangle {
    property string severity: "none"

    implicitWidth: ScreenTools.defaultFontPixelHeight * 0.5
    implicitHeight: implicitWidth
    radius: ScreenTools.defaultBorderRadius / 2
    color: {
        switch (severity) {
        case "warning":
            return dotPal.colorYellow
        case "fallback":
            return dotPal.colorYellowGreen
        case "hold":
            return dotPal.colorBlue
        case "return":
            return dotPal.accent
        case "land":
            return dotPal.colorOrange
        case "terminate":
            return dotPal.colorRed
        default:
            return dotPal.textSecondary
        }
    }

    QGCPalette {
        id: dotPal
    }
}
