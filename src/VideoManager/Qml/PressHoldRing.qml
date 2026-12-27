import QtQuick
import QtQuick.Shapes

import QGroundControl
import QGroundControl.Controls

/// A ring about a press on the video that fills until the press counts as held. Placed by its centre.
Shape {
    id: root

    /// Whether a press is being held.
    required property bool running
    /// How long until it counts as held, in milliseconds.
    required property int duration

    property real _progress: 0
    readonly property real _strokeWidth: ScreenTools.defaultFontPixelHeight / 4

    width: ScreenTools.defaultFontPixelHeight * 5
    height: width
    // A quick press shows none
    visible: running && _progress > 0.3
    preferredRendererType: Shape.CurveRenderer

    onRunningChanged: _progress = 0

    NumberAnimation on _progress {
        from: 0
        to: 1
        duration: root.duration
        running: root.running
    }

    component Arc: ShapePath {
        id: arc

        property real sweep: 360

        fillColor: "transparent"
        strokeWidth: root._strokeWidth
        capStyle: ShapePath.RoundCap

        PathAngleArc {
            centerX: root.width / 2
            centerY: root.height / 2
            radiusX: (root.width - root._strokeWidth) / 2
            radiusY: radiusX
            startAngle: -90
            sweepAngle: arc.sweep
        }
    }

    Arc { strokeColor: QGroundControl.globalPalette.windowTransparent }

    Arc {
        strokeColor: QGroundControl.globalPalette.colorGreen
        sweep: 360 * root._progress
    }
}
