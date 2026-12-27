import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Toggles full screen video.
Rectangle {
    id: root

    property VideoManager videoManager: QGroundControl.videoManager
    property bool showBackground: true ///< false: only the icon, as in a panel of its own
    property color iconColor: "white"

    signal toggled()

    implicitWidth: Math.max(ScreenTools.implicitButtonHeight, ScreenTools.minTouchPixels)
    implicitHeight: implicitWidth
    radius: ScreenTools.defaultBorderRadius
    color: showBackground ? Qt.rgba(0, 0, 0, 0.5) : "transparent"

    QGCColoredImage {
        anchors.centerIn: parent
        width: parent.width * 0.6
        height: width
        sourceSize.height: height
        source: root.videoManager.fullScreen ? "/InstrumentValueIcons/close.svg" : "/InstrumentValueIcons/screen-full.svg"
        fillMode: Image.PreserveAspectFit
        color: root.iconColor
    }

    MouseArea {
        anchors.fill: parent
        onClicked: {
            root.videoManager.fullScreen = !root.videoManager.fullScreen
            root.toggled()
        }
        // Takes the second click of a double-click, which would toggle back.
        onDoubleClicked: {}
    }
}
