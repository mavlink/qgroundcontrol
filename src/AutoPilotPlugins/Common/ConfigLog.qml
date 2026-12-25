import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// A log which the user can show or hide. While it is hidden the last line shows next to the toggle. Children are laid out
/// after that line, such as a button.
ColumnLayout {
    id: control

    property string log:    ""
    property bool   open:   false

    default property alias actionsData: toggleLayout.data

    Layout.fillWidth:   true
    spacing:            ScreenTools.defaultFontPixelHeight * 0.5

    QGCPalette { id: qgcPal }

    RowLayout {
        id:                 toggleLayout
        Layout.fillWidth:   true
        spacing:            ScreenTools.defaultFontPixelWidth

        QGCLabel {
            objectName: control.objectName + "Toggle"
            text:       (control.open ? qsTr("Hide log") + " ▾" : qsTr("Show log") + " ▸")
            color:      qgcPal.accent

            TapHandler {
                onTapped: control.open = !control.open
            }
        }

        QGCLabel {
            Layout.fillWidth:   true
            text:               control.log.split("\n").pop()
            font.family:        ScreenTools.fixedFontFamily
            font.pointSize:     ScreenTools.smallFontPointSize
            color:              qgcPal.textSecondary
            elide:              Text.ElideRight
            visible:            !control.open
        }
    }

    ScrollView {
        Layout.fillWidth:       true
        Layout.preferredHeight: ScreenTools.defaultFontPixelHeight * 9
        visible:                control.open
        clip:                   true

        TextArea {
            objectName:     control.objectName + "Text"
            readOnly:       true
            text:           control.log
            font.family:    ScreenTools.fixedFontFamily
            font.pointSize: ScreenTools.smallFontPointSize
            color:          qgcPal.textPrimary
            wrapMode:       TextEdit.Wrap

            background: Rectangle {
                color:          qgcPal.windowInset
                border.color:   qgcPal.borderSubtle
                radius:         ScreenTools.defaultBorderRadius
            }
        }
    }
}
