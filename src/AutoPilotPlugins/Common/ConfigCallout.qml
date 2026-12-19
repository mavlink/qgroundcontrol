import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Tinted box which tells the user what to do next or how something ended: a round icon, a title and a text. Children are
/// laid out after the text, such as the buttons for the next step.
Rectangle {
    id: control

    enum Kind {
        Plain,
        Active,
        Success,
        Error
    }

    property int    kind:   ConfigCallout.Plain
    /// A single character, the icon is hidden when empty
    property string icon:   ""
    property alias  title:  titleLabel.text
    property alias  text:   textLabel.text

    default property alias actionsData: contentLayout.data

    readonly property color _kindColor: kind === ConfigCallout.Success ? qgcPal.colorGreen :
                                            kind === ConfigCallout.Error ? qgcPal.colorRed : qgcPal.accent

    Layout.fillWidth:   true
    implicitHeight:     contentLayout.implicitHeight + ScreenTools.defaultFontPixelHeight
    radius:             ScreenTools.defaultBorderRadius
    color:              kind === ConfigCallout.Plain ? qgcPal.windowCard :
                            kind === ConfigCallout.Active ? qgcPal.accentSubtle : Qt.alpha(_kindColor, 0.12)
    border.color:       kind === ConfigCallout.Plain ? qgcPal.borderSubtle : _kindColor

    QGCPalette { id: qgcPal }

    RowLayout {
        id:                 contentLayout
        anchors.fill:       parent
        anchors.margins:    ScreenTools.defaultFontPixelHeight * 0.5
        spacing:            ScreenTools.defaultFontPixelWidth * 1.5

        Rectangle {
            implicitWidth:  ScreenTools.defaultFontPixelHeight * 2
            implicitHeight: implicitWidth
            radius:         implicitWidth / 2
            color:          control.kind === ConfigCallout.Plain ? qgcPal.windowInset : control._kindColor
            border.color:   qgcPal.borderSubtle
            visible:        control.icon !== ""

            QGCLabel {
                anchors.centerIn:   parent
                text:               control.icon
                font.bold:          true
                color:              control.kind === ConfigCallout.Plain ? qgcPal.textSecondary : qgcPal.window
            }
        }

        ColumnLayout {
            Layout.fillWidth:   true
            spacing:            0

            QGCLabel {
                id:                 titleLabel
                objectName:         control.objectName + "Title"
                Layout.fillWidth:   true
                font.pointSize:     ScreenTools.mediumFontPointSize
                font.bold:          true
                wrapMode:           Text.WordWrap
                color:              control.kind === ConfigCallout.Success ? qgcPal.successText :
                                        control.kind === ConfigCallout.Error ? qgcPal.errorText : qgcPal.textPrimary
            }

            QGCLabel {
                id:                 textLabel
                objectName:         control.objectName + "Text"
                Layout.fillWidth:   true
                color:              qgcPal.textSecondary
                wrapMode:           Text.WordWrap
                visible:            text !== ""
            }
        }
    }
}
