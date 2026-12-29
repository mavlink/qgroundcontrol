pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Scrollable list of NTRIP caster mountpoints. Highlights the active selection
/// and emits mountpointSelected() when the user picks one. The model rows must
/// expose: index, mountpoint, details, notes, problem, distanceKm. A row with a
/// problem says why the mountpoint cannot work, and can still be picked.
QGCListView {
    id: root

    /// Mountpoint of the active selection (rendered as highlighted / "Selected").
    property string selectedMountpoint

    signal mountpointSelected(string mountpoint)

    function distanceText(meters: real): string {
        const conversion = QGroundControl.unitsConversion
        const feet = QGroundControl.settingsManager.unitsSettings.horizontalDistanceUnits.rawValue
                     === UnitsSettings.HorizontalDistanceUnitsFeet
        const unitsPerLargeUnit = feet ? 5280 : 1000
        // Rounded as it is shown, so that 999.6 m reads "1.0 km" and not "1000 m".
        const units = Math.round(conversion.metersToAppSettingsHorizontalDistanceUnits(meters))
        if (units < unitsPerLargeUnit) {
            return conversion.metersToAppSettingsHorizontalDistanceUnitsString(meters, 0)
        }
        const largeUnits = units / unitsPerLargeUnit
        const number = largeUnits.toFixed(largeUnits < 99.95 ? 1 : 0)
        if (feet) {
            //: %1 is a distance in miles, such as 12.3 or 1250
            return qsTr("%1 mi").arg(number)
        }
        //: %1 is a distance in kilometers, such as 12.3 or 1250
        return qsTr("%1 km").arg(number)
    }

    Layout.fillWidth:       true
    Layout.preferredHeight: Math.min(root.contentHeight, ScreenTools.defaultFontPixelHeight * 20)
    spacing:                ScreenTools.defaultFontPixelHeight * 0.25

    QGCPalette { id: qgcPal }

    delegate: Rectangle {
        id: entry

        required property int     index
        required property string  mountpoint
        required property string  details
        required property string  notes
        required property string  problem
        required property real    distanceKm
        readonly property bool    selected: entry.mountpoint === root.selectedMountpoint
        readonly property color   _detailColor: entry.selected ? qgcPal.accentText : qgcPal.colorGrey

        width:      ListView.view.width
        height:     mountRow.height + ScreenTools.defaultFontPixelHeight * 0.5
        radius:     ScreenTools.defaultFontPixelHeight * 0.25
        color:      entry.selected ? qgcPal.accent
                               : entry.index % 2 === 0 ? qgcPal.windowCard : qgcPal.window

        RowLayout {
            id:             mountRow
            anchors.left:   parent.left
            anchors.right:  parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: ScreenTools.defaultFontPixelWidth

            // The filler of the name row lets this column take the free space, keeping buttons right-aligned in
            // rows with and without details.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: ScreenTools.defaultFontPixelWidth

                    QGCLabel {
                        Layout.minimumWidth: 0
                        elide: Text.ElideRight
                        text:       entry.mountpoint
                        textFormat: Text.PlainText
                        font.bold:  true
                        color:      entry.selected ? qgcPal.accentText : qgcPal.textPrimary
                    }
                    QGCLabel {
                        visible:    entry.selected
                        text:       qsTr("(selected)")
                        textFormat: Text.PlainText
                        font.pointSize: ScreenTools.smallFontPointSize
                        color:      qgcPal.accentText
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    QGCLabel {
                        objectName: "ntripMountpointDistance"
                        visible:    text !== ""
                        text:       entry.distanceKm >= 0 ? root.distanceText(entry.distanceKm * 1000) : ""
                        textFormat: Text.PlainText
                        font.pointSize: ScreenTools.smallFontPointSize
                        color:      entry._detailColor
                    }
                }

                QGCLabel {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: text !== ""
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: entry.details
                    font.pointSize: ScreenTools.smallFontPointSize
                    color:  entry._detailColor
                }

                QGCLabel {
                    objectName: "ntripMountpointNotes"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: text !== ""
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: entry.notes
                    font.pointSize: ScreenTools.smallFontPointSize
                    color:  entry._detailColor
                }

                GPSNoteLabel {
                    objectName: "ntripMountpointProblem"
                    visible: text !== ""
                    text: entry.problem
                    font.pointSize: ScreenTools.smallFontPointSize
                    color:  entry.selected ? qgcPal.accentText : qgcPal.warningText
                }
            }

            GPSButton {
                Layout.fillWidth: false
                text:       entry.selected ? qsTr("Selected") : qsTr("Select")
                enabled:    !entry.selected
                onClicked:  root.mountpointSelected(entry.mountpoint)
            }
        }
    }
}
