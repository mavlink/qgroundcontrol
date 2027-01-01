import QtQuick

import QGroundControl
import QGroundControl.Controls

import "TerrainStatusLogic.js" as Logic

/// The waypoints of the terrain chart above it: as many numbers as fit, a tick for every other one, and the names of
/// surveys and other patterns over the span they take. A click anywhere selects the nearest waypoint.
Item {
    id: root

    property var waypoints: []          ///< TerrainProfile.waypoints
    property int currentSequenceNumber: -1
    property real viewBegin: 0
    property real viewEnd: 0

    signal waypointClicked(int sequenceNumber)

    readonly property real _pixelsPerMeter: viewEnd > viewBegin ? width / (viewEnd - viewBegin) : 0
    readonly property int _currentIndex: waypoints.findIndex(waypoint => currentSequenceNumber >= waypoint.sequenceNumber
                                                                         && currentSequenceNumber <= waypoint.lastSequenceNumber)

    readonly property var _labels: waypoints.map((waypoint, i) => {
        const labelWidth = Math.max(metrics.advanceWidth(_labelText(waypoint)) + ScreenTools.defaultFontPixelWidth / 2, height)
        const middle = (Math.max(waypoint.begin, Math.min(viewBegin, waypoint.end)) + Math.min(waypoint.end, Math.max(viewEnd, waypoint.begin))) / 2
        return {
            center: Logic.labelCenter(_xOf(middle), labelWidth, width),
            width: labelWidth,
            number: waypoint.sequenceNumber,
            priority: i === _currentIndex ? 4 : waypoint.takeoff ? 3 : i === waypoints.length - 1 ? 2 : waypoint.patternName !== "" ? 1 : 0,
            inView: _inView(waypoint)
        }
    })
    readonly property var _labelsShown: Logic.labelsShown(_labels, ScreenTools.defaultFontPixelWidth / 2)

    function _xOf(distance) {
        return (distance - viewBegin) * _pixelsPerMeter
    }

    function _inView(waypoint) {
        return _xOf(waypoint.end) >= -1 && _xOf(waypoint.begin) <= width + 1
    }

    function selectNearest(distance) {
        const index = Logic.nearestWaypoint(waypoints, distance)
        if (index >= 0) {
            waypointClicked(waypoints[index].sequenceNumber)
        }
    }

    // The number of a pattern whose name is wider than its span
    function _labelText(waypoint) {
        const spanWidth = (waypoint.end - waypoint.begin) * _pixelsPerMeter
        return waypoint.patternName !== "" && metrics.advanceWidth(waypoint.patternName) < spanWidth ? waypoint.patternName : waypoint.label
    }

    implicitHeight: ScreenTools.defaultFontPixelHeight

    QGCPalette { id: qgcPal }

    FontMetrics {
        id: metrics
        font.family: ScreenTools.normalFontFamily
        font.pointSize: ScreenTools.smallFontPointSize
    }

    Repeater {
        model: root.waypoints

        Item {
            id: waypointItem

            required property int index
            required property var modelData
            readonly property bool current: index === root._currentIndex
            readonly property bool pattern: modelData.patternName !== ""
            readonly property bool labelShown: root._labelsShown[index] ?? false
            readonly property var label: root._labels[index]
            readonly property real beginX: root._xOf(modelData.begin)
            readonly property real endX: root._xOf(modelData.end)
            // As the area on the map, which is half transparent there. Solid when selected.
            readonly property color patternColor: current ? qgcPal.surveyPolygonInterior
                                                          : Qt.tint(qgcPal.window, Qt.alpha(qgcPal.surveyPolygonInterior, 0.5))
            readonly property bool labelFitsPattern: pattern && label !== undefined
                                                     && label.width <= Math.min(endX, root.width) - Math.max(beginX, 0)

            height: root.height
            z: current ? 1 : 0
            visible: root._inView(modelData)

            // Runs off the row where the pattern goes on out of view
            Item {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: ScreenTools.defaultFontPixelHeight * 0.15
                width: root.width
                clip: true
                visible: waypointItem.pattern

                Rectangle {
                    x: waypointItem.beginX
                    width: Math.max(waypointItem.endX - waypointItem.beginX, ScreenTools.defaultFontPixelWidth / 2)
                    height: parent.height
                    radius: ScreenTools.defaultBorderRadius
                    color: waypointItem.patternColor
                }
            }

            Rectangle {
                x: waypointItem.beginX
                width: 1
                height: ScreenTools.defaultFontPixelHeight * 0.2
                color: qgcPal.textSecondary
                visible: !waypointItem.pattern
            }

            Rectangle {
                x: waypointItem.label ? waypointItem.label.center - (width / 2) : 0
                y: ScreenTools.defaultFontPixelHeight * 0.2
                width: waypointItem.label ? waypointItem.label.width : 0
                height: parent.height - y
                radius: height / 2
                visible: waypointItem.labelShown
                color: waypointItem.labelFitsPattern ? "transparent" : waypointItem.pattern ? waypointItem.patternColor : waypointItem.current ? "green" : "transparent"

                QGCLabel {
                    objectName: "terrainStatus_waypoint_" + waypointItem.modelData.sequenceNumber
                    anchors.centerIn: parent
                    font.pointSize: ScreenTools.smallFontPointSize
                    font.bold: waypointItem.current || waypointItem.pattern
                    color: waypointItem.current ? "white" : qgcPal.textPrimary
                    text: root._labelText(waypointItem.modelData)
                }
            }
        }
    }

    QGCMouseArea {
        anchors.fill: parent
        onClicked: (mouse) => root.selectNearest(root.viewBegin + (mouse.x / root._pixelsPerMeter))
    }
}
