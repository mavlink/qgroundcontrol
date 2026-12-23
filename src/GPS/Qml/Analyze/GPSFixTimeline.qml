pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The fix types of a receiver over time. A better fix is a taller bar, so that the order does not depend on color.
GPSHistoryChart {
    id: root

    readonly property list<gpsFixPeriod> _periods: root.history.fixPeriods(root._at(root.tick))
    property gpsFixPeriod _noPeriod

    /// Gives a fix type as text.
    required property var fixName

    function _barHeight(fixType: int): real {
        switch (fixType) {
        case GPSFixQuality.NoFix:
            return 0.15
        case GPSFixQuality.Fix2D:
        case GPSFixQuality.Extrapolated: // not measured
            return 0.35
        case GPSFixQuality.Fix3D:
        case GPSFixQuality.Static: // a position the receiver was given
            return 0.55
        case GPSFixQuality.Differential:
            return 0.7
        case GPSFixQuality.RTKFloat:
            return 0.85
        case GPSFixQuality.RTKFixed:
            return 1
        default:
            return 0
        }
    }

    metric: -1

    QGCPalette { id: timelinePalette }

    Repeater {
        model: root._periods.length

        Rectangle {
            id: bar

            required property int index
            readonly property gpsFixPeriod period: index < root._periods.length ? root._periods[index] : root._noPeriod
            readonly property bool noFix: period.fixType <= GPSFixQuality.NoFix

            objectName: "gpsFixPeriod"
            x: parent.width * (1 - period.startedAgo / root.seconds)
            // The gap separates periods of the same height.
            width: Math.max(1, parent.width * (period.startedAgo - period.endedAgo) / root.seconds - 2)
            height: parent.height * root._barHeight(period.fixType)
            anchors.bottom: parent.bottom
            color: noFix ? timelinePalette.colorRed : timelinePalette.colorBlue

            QGCLabel {
                anchors.centerIn: parent
                visible: implicitWidth + ScreenTools.defaultFontPixelWidth <= bar.width && implicitHeight <= bar.height
                text: root.fixName(bar.period.fixType)
                color: timelinePalette.accentText
                font.pointSize: ScreenTools.smallFontPointSize
            }
        }
    }
}
