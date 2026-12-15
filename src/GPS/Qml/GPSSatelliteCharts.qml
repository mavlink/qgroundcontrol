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
    readonly property int _selectedIndex: _indexOf(_selection)
    property gpsSatellite _emptySatellite
    readonly property bool _wide: root.width >= ScreenTools.defaultFontPixelWidth * 74
    readonly property real _plotSize: Math.min(_wide ? root.width * 0.42 : root.width, ScreenTools.defaultFontPixelWidth * 58)
    readonly property bool _hasSky: root.satellites.some(s => s.directionKnown && s.elevationDegrees >= 0)

    function _indexOf(code: string): int {
        return code ? satellites.findIndex(s => satPalette.code(s) === code) : -1
    }

    function _select(index: int) {
        _selection = index === _selectedIndex ? "" : satPalette.code(satellites[index])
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
        if (_selectedIndex < 0) {
            _selection = ""
        }
        if (barFocus.activeFocus) {
            Qt.callLater(barFlow.restoreFocus)
        }
    }

    GPSConstellationPalette { id: satPalette }

    GPSNoteLabel {
        objectName: "gpsSatelliteDetails"
        text: {
            if (!root.satellites.length) {
                return qsTr("No satellites match the filters.")
            }
            const index = root._selectedIndex
            return index >= 0 && index < root.satellites.length ? root._description(root.satellites[index]) : qsTr("Select a satellite for details.")
        }
    }

    GridLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.satellites.length > 0
        columns: root._wide ? 2 : 1
        columnSpacing: ScreenTools.defaultFontPixelWidth * 2
        rowSpacing: root.spacing
        // The selected satellite's description can wrap and move the entire grid.
        onYChanged: Qt.callLater(barFlow.revealFocus)

        GPSSkyPlot {
            objectName: "gpsSkyPlot"
            Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
            Layout.preferredWidth: root._plotSize
            Layout.preferredHeight: Layout.preferredWidth
            visible: root._hasSky
            satellites: root.satellites
            selectedIndex: root._selectedIndex
            onSelected: (index) => root._select(index)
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

            // Keep keyboard focus in the chart while a changed model size replaces the delegates.
            FocusScope {
                id: barFocus

                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 0
                implicitHeight: barFlow.implicitHeight

                Flow {
                    id: barFlow

                    readonly property real barWidth: ScreenTools.smallFontPixelWidth * 5.5
                    readonly property int columns: Math.max(1, Math.floor((width + spacing) / (barWidth + spacing)))
                    property int tabIndex: 0
                    property string focusCode: ""

                    function restoreFocus() {
                        if (!barFocus.activeFocus) {
                            return
                        }
                        const index = focusCode === root._selection ? root._selectedIndex : root._indexOf(focusCode)
                        focusBar(index >= 0 ? index : Math.min(tabIndex, bars.count - 1))
                    }

                    function focusBar(index: int) {
                        const target = bars.itemAt(index)
                        if (target) {
                            target.forceActiveFocus(Qt.TabFocusReason)
                        }
                    }

                    function revealFocus() {
                        const bar = bars.itemAt(tabIndex)
                        if (!bar || !bar.activeFocus) {
                            return
                        }
                        for (let item = parent; item; item = item.parent) {
                            const viewport = item as Flickable
                            if (!viewport) {
                                continue
                            }
                            const top = bar.mapToItem(viewport.contentItem, 0, 0).y
                            const bottom = top + bar.height
                            if (top < viewport.contentY) {
                                viewport.contentY = top
                            } else if (bottom > viewport.contentY + viewport.height) {
                                viewport.contentY = bottom - viewport.height
                            }
                            break
                        }
                    }

                    width: parent.width
                    spacing: ScreenTools.defaultFontPixelWidth / 2

                    Repeater {
                        id: bars

                        // Preserve the delegates across signal updates. Satellite codes keep the selection stable when rows move.
                        model: root.satellites.length

                        delegate: Column {
                            id: bar

                            required property int index
                            readonly property gpsSatellite satellite: index >= 0 && index < root.satellites.length ? root.satellites[index] : root._emptySatellite
                            readonly property string code: satPalette.code(satellite)
                            readonly property color tint: satPalette.tint(satellite.constellation)
                            readonly property bool highlighted: index === root._selectedIndex

                            objectName: "gpsSatelliteBar"
                            width: barFlow.barWidth
                            activeFocusOnTab: index === Math.min(barFlow.tabIndex, bars.count - 1)
                            onActiveFocusChanged: {
                                if (activeFocus) {
                                    barFlow.tabIndex = index
                                    barFlow.focusCode = code
                                    barFlow.revealFocus()
                                }
                            }
                            Keys.onLeftPressed: barFlow.focusBar(index - 1)
                            Keys.onRightPressed: barFlow.focusBar(index + 1)
                            Keys.onUpPressed: barFlow.focusBar(index - barFlow.columns)
                            Keys.onDownPressed: barFlow.focusBar(index + barFlow.columns)
                            Keys.onSpacePressed: root._select(bar.index)
                            Keys.onReturnPressed: root._select(bar.index)
                            Keys.onEnterPressed: root._select(bar.index)
                            Accessible.role: Accessible.Button
                            Accessible.name: root._description(satellite)
                            Accessible.checkable: true
                            Accessible.checked: highlighted
                            Accessible.onPressAction: root._select(bar.index)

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
                                border.width: bar.activeFocus ? 2 : 0
                                border.color: satPalette.textPrimary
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
                                onTapped: root._select(bar.index)
                            }
                        }
                    }
                }
            }
        }
    }
}
