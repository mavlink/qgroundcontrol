import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

RowLayout {
    id:                 control
    Layout.fillWidth:   true
    spacing:            ScreenTools.defaultFontPixelWidth * 2

    property var tileSet: null

    signal clicked

    property int _tileCount: tileSet.totalTileCount

    QGCLabel {
        Layout.fillWidth:   true
        text:               tileSet.name
    }

    QGCLabel {
        id:     sizeLabel
        text:   _tileCount > 0 ? qsTr("%1 (%n tile(s))", "", _tileCount).arg(tileSet.downloadStatus) : tileSet.downloadStatus
    }

    Rectangle {
        width:   sizeLabel.height * 0.5
        height:  sizeLabel.height * 0.5
        radius:  width / 2
        color:   tileSet.complete ? "#31f55b" : "#fc5656"
        opacity: sizeLabel.text.length > 0 ? 1 : 0
    }

    QGCButton {
        text:       qsTr("Edit")
        onClicked:  control.clicked()
    }
}
