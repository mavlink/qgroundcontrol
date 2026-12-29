pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Compass tape over the video in the main view, centered on the vehicle's heading. Above the tape is where home is; on it
/// are the heading, the next waypoint, the direction of travel and where the camera points. What is beyond the tape's ends is
/// marked at the nearer one, with an arrow for the way to turn. It takes no clicks: they are the video's.
Rectangle {
    id: root

    property var vehicle: QGroundControl.multiVehicleManager.activeVehicle
    /// Whether there is a heading to show
    readonly property bool available: !!vehicle && !isNaN(_heading)
    readonly property real preferredWidth: ScreenTools.defaultFontPixelWidth * 60
    readonly property real minimumWidth: ScreenTools.defaultFontPixelWidth * 30

    readonly property real _visibleDegrees: 120
    readonly property real _pixelsPerDegree: width / _visibleDegrees
    readonly property real _heading: vehicle ? vehicle.heading.rawValue : NaN
    readonly property real _homeOffset: vehicle ? _offsetOf(vehicle.headingToHome.rawValue) : NaN
    readonly property real _waypointOffset: vehicle && vehicle.flightMode === vehicle.missionFlightMode
                                            ? _offsetOf(vehicle.headingToNextWP.rawValue) : NaN
    // Standing still, the course is noise
    readonly property real _courseOffset: vehicle && vehicle.groundSpeed.rawValue >= 0.5
                                          ? _offsetOf(vehicle.gps.courseOverGround.rawValue) : NaN
    readonly property var _gimbal: vehicle && vehicle.gimbalController ? vehicle.gimbalController.activeGimbal : null
    readonly property real _gimbalOffset: _gimbal ? _wrap(_gimbal.bodyYaw.rawValue) : NaN
    readonly property real _lineHeight: ScreenTools.defaultFontPixelHeight
    // The tape has the ticks above the labels
    readonly property real _tickRowHeight: _lineHeight * 0.5
    // The same in both themes, as they are over video
    readonly property color _color: "white"
    readonly property color _waypointColor: "#de8500"
    readonly property color _courseColor: "#00e04b"

    /// @p degrees as an angle from -180 up to 180
    function _wrap(degrees) {
        return ((degrees % 360) + 540) % 360 - 180
    }

    /// How far @p bearing is to the right of the heading, in degrees; negative to the left
    function _offsetOf(bearing) {
        return _wrap(bearing - _heading)
    }

    function _xOf(offset) {
        return width / 2 + offset * _pixelsPerDegree
    }

    implicitWidth: preferredWidth
    implicitHeight: homeLane.height + tape.height
    radius: ScreenTools.defaultBorderRadius
    color: Qt.rgba(0, 0, 0, 0.35)

    component StripLabel: QGCLabel {
        color: root._color
        style: Text.Outline
        styleColor: "black"
        font.pointSize: ScreenTools.smallFontPointSize
    }

    component StripIcon: QGCColoredImage {
        width: height
        height: root._lineHeight * 0.8
        sourceSize.height: height
        color: root._color
    }

    /// Its content at @p offset degrees from the heading, or at the end of the strip nearer to that
    component BearingMarker: Row {
        id: marker

        required property real offset
        property color arrowColor: root._color
        default property alias content: contentRow.data

        readonly property bool _beyondLeft: offset < -root._visibleDegrees / 2
        readonly property bool _beyondRight: offset > root._visibleDegrees / 2

        x: Math.max(0, Math.min(root._xOf(offset) - width / 2, root.width - width))
        visible: !isNaN(offset)

        StripIcon {
            objectName: "beyondLeft"
            anchors.verticalCenter: parent.verticalCenter
            source: "/InstrumentValueIcons/cheveron-left.svg"
            color: marker.arrowColor
            visible: marker._beyondLeft
        }

        Row {
            id: contentRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: ScreenTools.defaultFontPixelWidth / 2
        }

        StripIcon {
            objectName: "beyondRight"
            anchors.verticalCenter: parent.verticalCenter
            source: "/InstrumentValueIcons/cheveron-right.svg"
            color: marker.arrowColor
            visible: marker._beyondRight
        }
    }

    Item {
        id: homeLane
        width: parent.width
        height: root._lineHeight

        BearingMarker {
            objectName: "compassStrip_home"
            anchors.verticalCenter: parent.verticalCenter
            offset: root._homeOffset

            StripIcon {
                anchors.verticalCenter: parent.verticalCenter
                source: "/InstrumentValueIcons/home.svg"
            }

            StripLabel {
                objectName: "compassStrip_homeDistance"
                anchors.verticalCenter: parent.verticalCenter
                text: root.vehicle ? Number(root.vehicle.distanceToHome.value).toFixed(0) + " " + root.vehicle.distanceToHome.units : ""
            }
        }
    }

    Item {
        id: tape
        anchors.top: homeLane.bottom
        width: parent.width
        height: root._tickRowHeight + headingBox.height
        clip: true

        Repeater {
            model: 72

            Item {
                id: tick

                required property int index

                readonly property int _bearing: index * 5
                readonly property bool _major: _bearing % 15 === 0
                readonly property bool _compassPoint: _bearing % 45 === 0

                x: root._xOf(root._offsetOf(_bearing))
                // Those just beyond the ends still have part of their label on the tape
                visible: x > -root._lineHeight * 2 && x < root.width + root._lineHeight * 2

                Rectangle {
                    x: -width / 2
                    width: 1
                    height: root._lineHeight * (tick._major ? 0.4 : 0.2)
                    color: root._color
                }

                StripLabel {
                    // Part of a number would read as another one
                    readonly property bool _behindCamera: gimbalMarker.visible
                                                          && Math.abs(tick.x - gimbalMarker.x - gimbalMarker.width / 2) < (width + gimbalMarker.width) / 2
                    // 1 where it is clear of the heading, down to 0 right behind it
                    readonly property real _headingClearance: Math.min(1, Math.abs(tick.x - root.width / 2) / ((width + headingBox.numberWidth) / 2))

                    objectName: "compassStrip_label" + tick._bearing
                    x: -width / 2
                    y: root._tickRowHeight + (headingBox.height - height) / 2
                    text: tick._compassPoint ? [qsTr("N"), qsTr("NE"), qsTr("E"), qsTr("SE"), qsTr("S"), qsTr("SW"), qsTr("W"), qsTr("NW")][tick._bearing / 45]
                                             : tick._bearing
                    font.bold: tick._compassPoint
                    opacity: _headingClearance * _headingClearance
                    // Numbers only where they don't run into each other
                    visible: !_behindCamera && (tick._compassPoint || (tick._major && root._pixelsPerDegree * 15 > ScreenTools.defaultFontPixelWidth * 5))
                }
            }
        }

        // Shows exactly where home is, below its icon and distance
        Rectangle {
            x: root._xOf(root._homeOffset) - width / 2
            width: 3
            height: root._lineHeight * 0.4
            color: root._color
            visible: Math.abs(root._homeOffset) <= root._visibleDegrees / 2
        }

        // Points at the heading
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 3
            height: root._tickRowHeight
            color: root._color
        }

        // Up at the ticks, to stay clear of the heading
        StripIcon {
            objectName: "compassStrip_course"
            x: root._xOf(root._courseOffset) - width / 2
            height: root._lineHeight * 0.7
            source: "/InstrumentValueIcons/arrow-thick-up.svg"
            color: root._courseColor
            visible: Math.abs(root._courseOffset) <= root._visibleDegrees / 2
        }

        BearingMarker {
            objectName: "compassStrip_waypoint"
            offset: root._waypointOffset
            arrowColor: root._waypointColor

            Rectangle {
                width: root._lineHeight * 0.4
                height: width
                rotation: 45
                color: root._waypointColor
                border.color: "black"
            }
        }

        BearingMarker {
            id: gimbalMarker
            objectName: "compassStrip_gimbal"
            anchors.verticalCenter: headingBox.verticalCenter
            offset: root._gimbalOffset
            // Not behind the heading: a camera that points ahead needs no marker
            visible: !isNaN(offset) && Math.abs(offset) * root._pixelsPerDegree > (headingBox.numberWidth + width) / 2

            StripIcon { source: "/InstrumentValueIcons/camera.svg" }
        }

        Rectangle {
            id: headingBox
            objectName: "compassStrip_headingBox"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            width: numberWidth * 2
            height: headingLabel.height
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 0.3; color: Qt.rgba(0, 0, 0, 0.5) }
                GradientStop { position: 0.7; color: Qt.rgba(0, 0, 0, 0.5) }
                GradientStop { position: 1; color: "transparent" }
            }

            // Doesn't resize with the digits
            readonly property real numberWidth: ScreenTools.defaultFontPixelWidth * 6

            StripLabel {
                id: headingLabel
                objectName: "compassStrip_heading"
                anchors.centerIn: parent
                text: root.available ? qsTr("%1°").arg(root._heading.toFixed(0)) : ""
                font.pointSize: ScreenTools.defaultFontPointSize
                font.bold: true
            }
        }
    }
}
