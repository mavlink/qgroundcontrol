pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The satellite counts of a receiver, with the signal and direction of each satellite when it reports them.
ColumnLayout {
    id: root

    required property GPSReceiverFactGroup facts

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 3

    GPSConstellationPalette { id: satPalette }

    GPSNoteLabel {
        text: qsTr("Used / In view")
        color: satPalette.textSecondary
    }

    GPSConstellationCounts {
        id: counts

        facts: root.facts
        selectable: root.facts.satellites.length > 0
    }

    Loader {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        active: counts.selectable
        visible: active

        sourceComponent: ColumnLayout {
            id: panel

            readonly property int chartLimit: 128
            readonly property bool filtering: counts.selected >= 0 || usedOnly.checked
            readonly property list<gpsSatellite> matches: {
                const all = root.facts.satellites
                if (!filtering) {
                    return all
                }
                const system = counts.selected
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
