import QtQuick

import QGroundControl
import QGroundControl.Controls

// What a tile shows, by name, along the bottom of the tile, at the right: the Fly View's strip has an icon at the left.
Rectangle {
    id: root

    property alias text: label.text

    readonly property real _margin: ScreenTools.defaultFontPixelWidth / 2

    height:     label.height + root._margin
    color:      Qt.rgba(qgcPal.mapWidgetBorderDark.r, qgcPal.mapWidgetBorderDark.g, qgcPal.mapWidgetBorderDark.b, 0.6)
    visible:    root.text !== ""

    anchors {
        left:       parent.left
        right:      parent.right
        bottom:     parent.bottom
        margins:    1
    }

    QGCPalette { id: qgcPal }

    QGCLabel {
        id:                     label
        width:                  parent.width - root._margin
        anchors.centerIn:       parent
        textFormat:             Text.PlainText
        color:                  qgcPal.mapWidgetBorderLight
        font.pointSize:         ScreenTools.smallFontPointSize
        horizontalAlignment:    Text.AlignRight
        elide:                  Text.ElideRight
    }
}
