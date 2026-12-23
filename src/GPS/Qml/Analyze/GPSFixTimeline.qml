pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The fix types of a receiver over time. A better fix is a taller bar, so that the order does not depend on color.
GPSHistoryChart {
    id: root

    readonly property list<gpsFixPeriod> _periods: root.history.fixPeriods(root._at(root.tick))
    /// By GPSFixQuality. A static fix is a position the receiver was given, and an extrapolated one is not measured.
    readonly property var _heights: [0, 0.15, 0.35, 0.55, 0.7, 0.85, 1, 0.55, 0.35]

    property gpsFixPeriod _noPeriod

    /// Gives a fix type as text.
    required property var fixName

    metric: -1

    QGCPalette { id: timelinePalette }

    Repeater {
        model: root._periods.length

        Rectangle {
            id: bar

            required property int index
            readonly property gpsFixPeriod period: index < root._periods.length ? root._periods[index] : root._noPeriod
            readonly property bool noFix: period.fixType <= 1

            objectName: "gpsFixPeriod"
            x: parent.width * (1 - period.startedAgo / root.seconds)
            // The gap separates periods of the same height.
            width: Math.max(1, parent.width * (period.startedAgo - period.endedAgo) / root.seconds - 2)
            height: parent.height * (root._heights[period.fixType] ?? 0)
            anchors.bottom: parent.bottom
            color: noFix ? timelinePalette.colorRed : timelinePalette.colorBlue

            QGCLabel {
                anchors.centerIn: parent
                visible: implicitWidth + ScreenTools.defaultFontPixelWidth <= bar.width && implicitHeight <= bar.height
                text: root.fixName(bar.period.fixType)
                color: "white"
                font.pointSize: ScreenTools.smallFontPointSize
            }
        }
    }
}
