pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

ColumnLayout {
    id: root

    required property list<gpsSatellite> satellites
    property string _selection: ""
    property gpsSatellite _emptySatellite
    readonly property bool _wide: root.width >= ScreenTools.defaultFontPixelWidth * 74
    readonly property real _plotSize: Math.min(_wide ? root.width * 0.42 : root.width, ScreenTools.defaultFontPixelWidth * 58)
    readonly property bool _hasSky: root.satellites.some(s => s.directionKnown && s.elevationDegrees >= 0)

    function _select(code: string) {
        root._selection = root._selection === code ? "" : code
    }

    function _description(satellite: gpsSatellite): string {
        const name = qsTr("%1 %2").arg(satPalette.nameOf(satellite.constellation)).arg(satellite.satelliteId)
        const strength = satellite.signalDbHz ? qsTr("%1 dB-Hz").arg(satellite.signalDbHz) : qsTr("No signal reported")
        const use = !satellite.useKnown ? qsTr("Use unknown") : satellite.used ? qsTr("Used") : qsTr("Unused")
        const direction = satellite.directionKnown
            ? qsTr("Azimuth %1° · Elevation %2°").arg(satellite.azimuthDegrees).arg(satellite.elevationDegrees)
            : qsTr("Direction unknown")
        return [name, strength, use, direction].join(" · ")
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2
    onSatellitesChanged: {
        if (_selection && !satellites.some(s => satPalette.code(s) === _selection)) {
            _selection = ""
        }
    }

    GPSConstellationPalette { id: satPalette }

    GPSNoteLabel {
        objectName: "gpsSatelliteDetails"
        text: {
            if (!root.satellites.length) {
                return qsTr("No satellites match the filters.")
            }
            if (root._selection) {
                const selected = root.satellites.find(s => satPalette.code(s) === root._selection)
                if (selected) {
                    return root._description(selected)
                }
            }
            return qsTr("Select a satellite for details.")
        }
    }

    GridLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.satellites.length > 0
        columns: root._wide ? 2 : 1
        columnSpacing: ScreenTools.defaultFontPixelWidth * 2
        rowSpacing: root.spacing

        GPSSkyPlot {
            objectName: "gpsSkyPlot"
            Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
            Layout.preferredWidth: root._plotSize
            Layout.preferredHeight: Layout.preferredWidth
            visible: root._hasSky
            satellites: root.satellites
            selectedCode: root._selection
            onSelected: (code) => root._select(code)
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
            Layout.alignment: Qt.AlignTop

            GPSNoteLabel {
                text: root.satellites.some(s => !s.useKnown)
                      ? qsTr("Signal (dB-Hz) · Filled = used · Outline = unused · Square marker or ? = use unknown")
                      : qsTr("Signal (dB-Hz) · Filled = used · Outline = unused")
                color: satPalette.textSecondary
                font.pointSize: ScreenTools.smallFontPointSize
            }

            Flow {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 0
                spacing: ScreenTools.defaultFontPixelWidth / 2

                Repeater {
                    // Preserve the delegates across signal updates. Satellite codes keep the selection stable when rows move.
                    model: root.satellites.length

                    delegate: Column {
                        id: bar

                        required property int index
                        readonly property gpsSatellite satellite: index >= 0 && index < root.satellites.length ? root.satellites[index] : root._emptySatellite
                        readonly property string code: satPalette.code(satellite)
                        readonly property color tint: satPalette.tint(satellite.constellation)
                        readonly property bool highlighted: root._selection === code

                        objectName: "gpsSatelliteBar"
                        width: ScreenTools.smallFontPixelWidth * 5.5
                        Accessible.role: Accessible.Button
                        Accessible.name: root._description(satellite)
                        Accessible.onPressAction: root._select(code)

                        QGCLabel {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: bar.satellite.signalDbHz || "–"
                            color: satPalette.textSecondary
                            font.pointSize: ScreenTools.smallFontPointSize
                        }

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width * 0.6
                            height: ScreenTools.defaultFontPixelHeight * 2.5
                            color: satPalette.windowInset
                            radius: ScreenTools.defaultFontPixelWidth / 4

                            Rectangle {
                                objectName: "gpsSatelliteBarLevel"
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: parent.height * Math.min(bar.satellite.signalDbHz / 60, 1)
                                radius: parent.radius
                                color: bar.satellite.used ? bar.tint : "transparent"
                                border.color: bar.tint
                                border.width: 2
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: satelliteLabel.implicitHeight + ScreenTools.defaultFontPixelHeight / 4
                            color: bar.highlighted ? satPalette.accent : "transparent"
                            radius: height / 4

                            QGCLabel {
                                id: satelliteLabel

                                anchors.centerIn: parent
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: bar.satellite.useKnown ? bar.code : qsTr("%1?").arg(bar.code)
                                color: bar.highlighted ? satPalette.accentText : satPalette.textPrimary
                                font.pointSize: ScreenTools.smallFontPointSize
                                fontSizeMode: Text.HorizontalFit
                            }
                        }

                        TapHandler {
                            gesturePolicy: TapHandler.WithinBounds
                            onTapped: root._select(bar.code)
                        }
                    }
                }
            }
        }
    }
}
