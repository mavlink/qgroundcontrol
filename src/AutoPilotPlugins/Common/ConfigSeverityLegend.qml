import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Row of severity dots with their labels
RowLayout {
    /// [{ severity, text }, ...]
    property var entries: []

    spacing: ScreenTools.defaultFontPixelWidth * 2

    QGCPalette {
        id: qgcPal
    }

    Repeater {
        model: entries

        RowLayout {
            spacing: ScreenTools.defaultFontPixelWidth / 2

            required property var modelData

            ConfigSeverityDot {
                severity: modelData.severity
            }

            QGCLabel {
                text: modelData.text
                font.pointSize: ScreenTools.smallFontPointSize
                color: qgcPal.textSecondary
            }
        }
    }
}
