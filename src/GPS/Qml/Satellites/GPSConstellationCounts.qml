pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The satellites a receiver uses and sees in each constellation.
Flow {
    id: root

    required property GPSReceiverFactGroup facts
    property bool selectable: false
    /// The selected constellation, or -1.
    property int selected: -1
    readonly property list<gpsConstellationCount> _systems: root.facts.constellations
    property gpsConstellationCount _emptySystem

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    Layout.preferredWidth: 0
    spacing: ScreenTools.defaultFontPixelWidth / 2
    on_SystemsChanged: {
        if (selected >= 0 && !_systems.some(s => s.constellation === selected)) {
            selected = -1
        }
    }
    onSelectableChanged: if (!selectable) selected = -1

    GPSConstellationPalette { id: satPalette }

    Repeater {
        model: root._systems.length

        delegate: QGCButton {
            id: chip

            required property int index
            readonly property gpsConstellationCount system: index >= 0 && index < root._systems.length ? root._systems[index] : root._emptySystem

            objectName: "gpsConstellationCount"
            text: qsTr("%1 %2/%3").arg(chip.system.constellationName)
                                   .arg(chip.system.used < 0 ? "–" : String(chip.system.used)).arg(chip.system.inView)
            textColor: primary ? satPalette.accentText : satPalette.textPrimary
            small: true
            pointSize: ScreenTools.defaultFontPointSize
            backRadius: height / 2
            implicitWidth: implicitContentWidth + leftPadding + rightPadding
            leftPadding: dot.width + ScreenTools.defaultFontPixelWidth * 1.25
            rightPadding: ScreenTools.defaultFontPixelWidth * 0.75
            enabled: root.selectable
            focusPolicy: Qt.StrongFocus
            primary: root.selected === chip.system.constellation
            Accessible.checkable: root.selectable
            Accessible.checked: primary
            onClicked: root.selected = primary ? -1 : chip.system.constellation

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
