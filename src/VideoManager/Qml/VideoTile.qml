pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls

// One video source in a tile: its picture over its name, or why there is no picture.
Rectangle {
    id: root

    /// The source shown: a stream or the USB camera.
    required property VideoStreamController source
    /// The manager the source is one of.
    property VideoManager videoManager: QGroundControl.videoManager
    /// Whether the tile is on display: the source plays into it only then.
    property bool shown: true

    // A lost stream's last frame stays up, under a notice, while it reconnects.
    readonly property bool _streamLost: root.source.reconnecting
    readonly property bool _hasPicture: root.source.decoding || root._streamLost
    readonly property real _margin: ScreenTools.defaultFontPixelWidth / 2

    signal clicked()

    color:          qgcPal.mapWidgetBorderDark
    border.color:   qgcPal.mapWidgetBorderLight
    border.width:   1
    // The placeholder's picture is cropped to fill the tile, and a notice can be taller than a small one.
    clip:           true

    QGCPalette { id: qgcPal }

    NoVideoPlaceholder {
        anchors.fill:       parent
        anchors.margins:    root.border.width
        videoManager:       root.videoManager
        visible:            !root._hasPicture
    }

    // The source plays into its output: it has one only while the tile is on display, so the stream of a tile that
    // isn't shown isn't decoded. Not by the tile's visibility: out of sight behind another view, as the Fly View is
    // behind the Plan view, the stream plays on like the main picture's, or coming back would wait for a keyframe.
    Loader {
        anchors.fill:       parent
        anchors.margins:    root.border.width
        active:             root.shown
        visible:            root._hasPicture

        sourceComponent: VideoStreamOutput {
            stream: root.source
        }
    }

    VideoLossLabel {
        anchors.centerIn:   parent
        maximumWidth:       root.width - (2 * root._margin)
        stream:             root.source
    }

    TileNameLabel { text: root.source.displayName }

    MouseArea {
        anchors.fill:       parent
        onClicked:          root.clicked()
        onDoubleClicked:    {} // The second click of a double-click on the tile that was here
    }
}
