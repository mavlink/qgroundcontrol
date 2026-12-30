import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Credit of what a map shows, in the bottom left corner of the map it is a child of
QGCMapLabel {
    /// Larger margins keep the credit clear of what a view puts in that corner
    property real leftMargin: _margin
    property real bottomMargin: _margin

    readonly property real _margin: ScreenTools.defaultFontPixelWidth / 2

    anchors.left: parent.left
    anchors.bottom: parent.bottom
    anchors.leftMargin: leftMargin
    anchors.bottomMargin: bottomMargin
    // The other half is left to what a view puts in the bottom right corner
    width: Math.min(implicitWidth, (parent.width - leftMargin) / 2)
    font.pointSize: ScreenTools.smallFontPointSize
    wrapMode: Text.WordWrap
    // An imported file can have a credit of any length and content
    textFormat: Text.PlainText
    maximumLineCount: 4
    elide: Text.ElideRight
}
