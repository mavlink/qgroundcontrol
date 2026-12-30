import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

Item {
    id: root

    default property alias contentItem: mainLayout.data

    property var _shownGroups: []   ///< Outlined groups, the first of which is scrolled to

    /// Scrolls to the first of the groups at groupIndices, their positions in the page definition, and outlines all of
    /// them for a moment
    function showGroups(groupIndices) {
        _shownGroups = groupIndices.map(groupIndex => mainLayout.children[groupIndex]).filter(group => group)
        _scrollToShownGroup()
        if (_shownGroups.length > 0) {
            outlineAnimation.restart()
        } else {
            outlineAnimation.stop()
        }
    }

    function _scrollToShownGroup() {
        if (_shownGroups.length > 0) {
            const maxContentY = Math.max(0, flickable.contentHeight - flickable.height)
            flickable.contentY = Math.min(_shownGroups[0].y, maxContentY)
        }
    }

    // A page which has just loaded is laid out after showGroups(), and its groups can still change size
    Connections {
        target: root._shownGroups.length > 0 ? root._shownGroups[0] : null
        function onYChanged() { root._scrollToShownGroup() }
    }

    QGCPalette { id: qgcPal }

    QGCFlickable {
        id:                 flickable
        objectName:         "settingsPageFlickable"
        anchors.fill:       parent
        contentWidth:       mainLayout.width
        contentHeight:      mainLayout.height
        onContentHeightChanged: root._scrollToShownGroup()
        onHeightChanged: root._scrollToShownGroup()
        onMovementStarted: root.showGroups([])

        ColumnLayout {
            id:         mainLayout
            objectName: "settingsPageLayout"
            x:          Math.max(0, root.width / 2 - width / 2)
            width:      Math.min(Math.max(implicitWidth, ScreenTools.defaultFontPixelWidth * 50), root.width)
            spacing:    ScreenTools.defaultFontPixelHeight
        }

        Item {
            id: outlines

            Repeater {
                model: root._shownGroups

                Rectangle {
                    required property var modelData

                    objectName: "settingsGroupOutline"
                    x: mainLayout.x + modelData.x
                    y: modelData.y
                    width: modelData.width
                    height: modelData.height
                    color: "transparent"
                    border.color: qgcPal.accent
                    border.width: 2
                    radius: ScreenTools.defaultFontPixelHeight / 2
                }
            }
        }
    }

    // Above the page to see every press on it, without taking any: a change to a setting must not scroll the page
    Item {
        anchors.fill: parent

        PointHandler {
            onActiveChanged: {
                if (active) {
                    root.showGroups([])
                }
            }
        }
    }

    SequentialAnimation {
        id: outlineAnimation

        PropertyAction { target: outlines; property: "opacity"; value: 1 }
        PauseAnimation { duration: 1500 }
        NumberAnimation { target: outlines; property: "opacity"; to: 0; duration: 500 }

        onFinished: root._shownGroups = []
    }
}
