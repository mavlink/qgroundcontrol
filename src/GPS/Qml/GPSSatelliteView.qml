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

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 3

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

            delegate: Rectangle {
                id: chip

                required property int index
                readonly property gpsConstellationCount system: index >= 0 && index < root._systems.length ? root._systems[index] : root._emptySystem

                implicitWidth: content.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.5
                implicitHeight: content.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.4
                radius: implicitHeight / 2
                color: satPalette.windowCard
                border.color: satPalette.borderSubtle

                Row {
                    id: content

                    anchors.centerIn: parent
                    spacing: ScreenTools.defaultFontPixelWidth / 2

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: ScreenTools.smallFontPixelHeight * 0.6
                        height: width
                        radius: width / 2
                        color: satPalette.tint(chip.system.constellation)
                    }

                    QGCLabel {
                        objectName: "gpsConstellationCount"
                        text: qsTr("%1 %2/%3").arg(satPalette.nameOf(chip.system.constellation))
                                               .arg(chip.system.used < 0 ? "–" : String(chip.system.used)).arg(chip.system.inView)
                        textFormat: Text.PlainText
                        font.pointSize: ScreenTools.defaultFontPointSize
                    }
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

        sourceComponent: GPSSatelliteCharts {
            satellites: root.facts.satellites
        }
    }
}
