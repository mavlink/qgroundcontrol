pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

ColumnLayout {
    id: root

    required property GPSReceiverFactGroup facts
    readonly property list<gpsConstellationCount> _systems: root.facts.constellations
    property gpsConstellationCount _emptySystem
    property int _constellation: -1

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 3
    on_SystemsChanged: {
        if (_constellation >= 0 && !_systems.some(s => s.constellation === _constellation)) {
            _constellation = -1
        }
    }

    GPSConstellationPalette { id: satPalette }

    RowLayout {
        Layout.fillWidth: true

        GPSNoteLabel {
            text: qsTr("Used / In view")
            color: satPalette.textSecondary
        }

        QGCButton {
            id: toggle

            objectName: "gpsSatelliteViewToggle"
            visible: root.facts.satellites.length > 0
            checkable: true
            focusPolicy: Qt.StrongFocus
            text: checked ? qsTr("Hide signals") : qsTr("Show signals")
        }
    }

    Flow {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        spacing: ScreenTools.defaultFontPixelWidth / 2

        Repeater {
            model: root._systems.length

            delegate: QGCButton {
                id: chip

                required property int index
                readonly property gpsConstellationCount system: index >= 0 && index < root._systems.length ? root._systems[index] : root._emptySystem

                objectName: "gpsConstellationCount"
                text: qsTr("%1 %2/%3").arg(satPalette.nameOf(chip.system.constellation))
                                       .arg(chip.system.used < 0 ? "–" : String(chip.system.used)).arg(chip.system.inView)
                small: true
                pointSize: ScreenTools.defaultFontPointSize
                backRadius: height / 2
                implicitWidth: implicitContentWidth + leftPadding + rightPadding
                leftPadding: dot.width + ScreenTools.defaultFontPixelWidth * 1.25
                rightPadding: ScreenTools.defaultFontPixelWidth * 0.75
                enabled: toggle.visible
                focusPolicy: Qt.StrongFocus
                primary: root._constellation === chip.system.constellation
                Accessible.checkable: true
                Accessible.checked: primary
                onClicked: {
                    root._constellation = primary ? -1 : chip.system.constellation
                    toggle.checked = true
                }

                Rectangle {
                    id: dot

                    anchors.verticalCenter: parent.verticalCenter
                    x: ScreenTools.defaultFontPixelWidth * 0.75
                    width: ScreenTools.smallFontPixelHeight * 0.6
                    height: width
                    radius: width / 2
                    color: satPalette.tint(chip.system.constellation)
                }
            }
        }
    }

    Loader {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        active: toggle.visible && toggle.checked
        visible: active
        onActiveChanged: if (!active) root._constellation = -1

        sourceComponent: ColumnLayout {
            id: panel

            readonly property int chartLimit: 128
            readonly property bool filtering: root._constellation >= 0 || usedOnly.checked
            readonly property list<gpsSatellite> matches: {
                const all = root.facts.satellites
                if (!filtering) {
                    return all
                }
                const system = root._constellation
                const used = usedOnly.checked
                return all.filter(s => (system < 0 || s.constellation === system) && (!used || s.used))
            }

            spacing: root.spacing

            QGCCheckBox {
                id: usedOnly

                objectName: "gpsSatellitesUsedOnly"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                focusPolicy: Qt.StrongFocus
                text: qsTr("Used in fix only")
            }

            GPSNoteLabel {
                objectName: "gpsSatelliteFilterCount"
                visible: panel.filtering
                text: qsTr("Filter matches %1 of %2.").arg(panel.matches.length).arg(root.facts.satellites.length)
                color: satPalette.textSecondary
            }

            GPSNoteLabel {
                objectName: "gpsSatelliteDetailLimit"
                visible: panel.matches.length > panel.chartLimit
                text: qsTr("Showing the first %1 of %2 satellites.").arg(panel.chartLimit).arg(panel.matches.length)
                color: satPalette.textSecondary
            }

            GPSSatelliteCharts {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                satellites: panel.matches.length > panel.chartLimit ? panel.matches.slice(0, panel.chartLimit) : panel.matches
            }
        }
    }
}
