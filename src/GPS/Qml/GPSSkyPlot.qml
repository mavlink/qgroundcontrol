pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// North up, with the horizon at the rim and elevation rings at 30 and 60 degrees.
Item {
    id: root

    required property list<gpsSatellite> satellites
    required property int selectedIndex
    property gpsSatellite _emptySatellite
    readonly property real _markerSize: ScreenTools.smallFontPixelHeight * 1.5
    readonly property int _plottedCount: satellites.filter(s => root._canPlot(s)).length
    readonly property real _spacing: _radius / Math.sqrt(Math.max(1, _plottedCount))
    readonly property bool _crowded: _spacing < _markerSize * 0.95
    readonly property real _radius: Math.max(0, Math.min(width, height) / 2 - _markerSize / 2 - ScreenTools.defaultFontPixelHeight * 1.4)

    signal selected(int index)

    function _canPlot(satellite: gpsSatellite): bool {
        return satellite.directionKnown && satellite.elevationDegrees >= 0
    }

    visible: _plottedCount > 0

    GPSConstellationPalette { id: satPalette }

    Repeater {
        model: [1, 2 / 3, 1 / 3]

        Rectangle {
            required property real modelData

            anchors.centerIn: parent
            width: root._radius * 2 * modelData
            height: width
            radius: width / 2
            color: modelData === 1 ? satPalette.windowInset : "transparent"
            border.color: satPalette.borderSubtle
        }
    }

    Repeater {
        model: [qsTr("N"), qsTr("E"), qsTr("S"), qsTr("W")]

        Item {
            id: axis

            required property int index
            required property string modelData

            anchors.centerIn: parent
            rotation: index * 90

            Rectangle {
                y: -root._radius
                width: 1
                height: root._radius
                color: satPalette.borderSubtle
            }

            QGCLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                y: -root._radius - root._markerSize / 2 - height - ScreenTools.defaultFontPixelHeight / 3
                rotation: -axis.rotation
                text: axis.modelData
                color: satPalette.textSecondary
                font.pointSize: ScreenTools.smallFontPointSize
            }
        }
    }

    Repeater {
        model: root.satellites.length

        delegate: Rectangle {
            id: marker

            required property int index
            readonly property gpsSatellite satellite: index >= 0 && index < root.satellites.length ? root.satellites[index] : root._emptySatellite
            readonly property bool highlighted: index === root.selectedIndex
            readonly property color tint: satPalette.tint(satellite.constellation)
            readonly property real distance: root._radius * (90 - satellite.elevationDegrees) / 90
            readonly property real bearing: satellite.azimuthDegrees * Math.PI / 180

            objectName: "gpsSkyPlotSatellite"
            visible: root._canPlot(satellite)
            x: root.width / 2 + distance * Math.sin(bearing) - width / 2
            y: root.height / 2 - distance * Math.cos(bearing) - height / 2
            z: highlighted ? 2 : satellite.used ? 1 : 0
            width: root._crowded && !highlighted ? Math.max(root._markerSize * 0.4, root._spacing * 0.85) : root._markerSize
            height: width
            radius: satellite.useKnown ? width / 2 : 0
            color: satellite.used ? tint : satPalette.windowInset
            border.color: tint
            border.width: 2

            Rectangle {
                anchors.centerIn: parent
                visible: marker.highlighted
                width: parent.width + ScreenTools.defaultFontPixelWidth
                height: width
                radius: width / 2
                border.color: satPalette.textPrimary
                border.width: 2
                color: "transparent"
            }

            QGCLabel {
                anchors.centerIn: parent
                visible: !root._crowded || marker.highlighted
                width: parent.width - marker.border.width * 2
                horizontalAlignment: Text.AlignHCenter
                text: marker.satellite.satelliteId
                color: marker.satellite.used ? satPalette.window : satPalette.textPrimary
                font.pointSize: ScreenTools.smallFontPointSize
                fontSizeMode: Text.HorizontalFit
                minimumPointSize: ScreenTools.smallFontPointSize / 2
            }

            TapHandler {
                gesturePolicy: TapHandler.WithinBounds
                onTapped: root.selected(marker.index)
            }
        }
    }
}
