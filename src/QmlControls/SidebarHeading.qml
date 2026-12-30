import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Heading above a group of buttons in a sidebar navigation list
QGCCaptionLabel {
    Layout.topMargin: ScreenTools.defaultFontPixelHeight / 2
    Layout.bottomMargin: ScreenTools.defaultFontPixelHeight / 4
    Layout.leftMargin: ScreenTools.defaultFontPixelWidth * 0.75
}
