import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Progress through a known set of steps, with one segment for each.
RowLayout {
    id: control

    enum State {
        Pending,
        Active,
        Done,
        Failed
    }

    /// The State of each step
    property var states: []
    /// Optional captions which show below the segments
    property var labels: []

    Layout.fillWidth:   true
    spacing:            ScreenTools.defaultFontPixelWidth * 0.5

    QGCPalette { id: qgcPal }

    Repeater {
        model: control.states.length

        ColumnLayout {
            id: segment

            required property int index

            readonly property int       _state: control.states[index] ?? ConfigSegmentBar.Pending
            readonly property string    _label: control.labels[index] ?? ""

            Layout.fillWidth:       true
            Layout.preferredWidth:  1   // Equal segments, whatever the length of the labels
            spacing:                ScreenTools.defaultFontPixelHeight * 0.25

            Rectangle {
                Layout.fillWidth:   true
                implicitHeight:     ScreenTools.defaultFontPixelHeight * 0.5
                radius:             height / 2
                color:              segment._state === ConfigSegmentBar.Done ? qgcPal.colorGreen :
                                        segment._state === ConfigSegmentBar.Failed ? qgcPal.colorRed :
                                        segment._state === ConfigSegmentBar.Active ? qgcPal.accent : qgcPal.windowInset
                border.color:       segment._state === ConfigSegmentBar.Pending ? qgcPal.borderSubtle : color
            }

            QGCCaptionLabel {
                Layout.fillWidth:   true
                elide:              Text.ElideRight
                color:              segment._state === ConfigSegmentBar.Pending ? qgcPal.textSecondary : qgcPal.textPrimary
                text:               (segment._state === ConfigSegmentBar.Done ? "✓ " : segment._state === ConfigSegmentBar.Failed ? "! " : "") + segment._label
                visible:            segment._label !== ""
            }
        }
    }
}
