pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// One value of a receiver's solution over time. The charts of a page share a time range and a cursor.
ColumnLayout {
    id: root

    required property GPSSolutionHistory history
    required property string title
    /// The value under the cursor, or the latest one.
    required property string valueText
    required property int seconds
    /// Changes when the chart should be drawn again.
    required property int tick
    /// Seconds before now of the cursor, negative without one.
    required property real cursorAgo
    property int metric: GPSSolutionHistory.Accuracy
    /// Converts a value to the unit it is shown in.
    property real unitFactor: 1
    /// Gives a value in the shown unit as text.
    property var format: value => value.toString()
    property bool logarithmic: false
    property bool fromZero: true
    /// The least top of a scale that starts at zero, so that its labels differ.
    property real minimumTop: 10
    /// Content in place of a line; it fills the plot.
    default property alias plotContent: plot.data

    readonly property bool _drawsLine: root.metric >= 0
    readonly property real _minimum: root._drawsLine ? root.history.minimum(root.metric, root._at(root.tick)) * root.unitFactor : NaN
    readonly property real _maximum: root._drawsLine ? root.history.maximum(root.metric, root._at(root.tick)) * root.unitFactor : NaN
    readonly property bool _hasValues: !isNaN(root._maximum)
    readonly property real _top: root._upperBound(root._maximum)
    readonly property real _bottom: root._lowerBound(root._minimum)
    readonly property real _middle: root.logarithmic ? Math.sqrt(root._top * root._bottom) : (root._top + root._bottom) / 2

    signal cursorMoved(real secondsAgo)

    /// The time range. Passing the tick makes a binding follow it.
    function _at(tick: int): int {
        return root.seconds
    }

    function _agoAt(x: real): real {
        return Math.max(0, Math.min(root.seconds, root.seconds * (1 - x / plot.width)))
    }

    function _upperBound(value: real): real {
        if (root.logarithmic) {
            return value > 0 ? Math.pow(10, Math.floor(Math.log10(value)) + 1) : 1
        }
        if (!root.fromZero) {
            return Math.floor(value / 10) * 10 + 10
        }
        if (!(value > root.minimumTop)) {
            return root.minimumTop
        }
        const step = Math.pow(10, Math.floor(Math.log10(value)))
        return [1, 2, 5, 10].map(multiple => multiple * step).find(bound => bound >= value) ?? 10 * step
    }

    function _lowerBound(value: real): real {
        if (root.logarithmic) {
            return value > 0 ? Math.pow(10, Math.ceil(Math.log10(value)) - 1) : 0.1
        }
        return root.fromZero ? 0 : Math.floor(value / 10) * 10
    }

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 4
    Accessible.role: Accessible.Chart
    Accessible.name: root.title
    Accessible.description: root.valueText

    QGCPalette { id: qgcPal }

    RowLayout {
        Layout.fillWidth: true

        QGCLabel {
            Layout.fillWidth: true
            text: root.title
            elide: Text.ElideRight
        }

        QGCLabel {
            objectName: "gpsHistoryValue"
            text: root.valueText
            font.bold: true
        }
    }

    Rectangle {
        id: plot

        Layout.fillWidth: true
        Layout.preferredHeight: ScreenTools.defaultFontPixelHeight * (root._drawsLine ? 6 : 2.5)
        color: qgcPal.windowInset
        clip: true

        Repeater {
            model: root._drawsLine ? 3 : 0

            Rectangle {
                required property int index

                y: Math.round((plot.height - 1) * index / 2)
                width: plot.width
                height: 1
                color: qgcPal.borderSubtle
            }
        }

        Shape {
            anchors.fill: parent
            visible: root._drawsLine
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: qgcPal.colorBlue
                strokeWidth: 2
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap

                PathMultiline {
                    objectName: "gpsHistoryLines"
                    paths: root._hasValues
                           ? root.history.lines(root.metric, root._at(root.tick), plot.width, plot.height, root._bottom / root.unitFactor, root._top / root.unitFactor)
                           : []
                }
            }
        }

        Repeater {
            model: root._hasValues ? [root._top, root._middle, root._bottom] : []

            QGCLabel {
                required property int index
                required property real modelData

                objectName: "gpsHistoryScale"
                x: ScreenTools.defaultFontPixelWidth / 2
                // Below its line, except at the bottom.
                y: Math.min(plot.height - height, plot.height * index / 2)
                z: 1
                text: root.format(modelData)
                color: qgcPal.textSecondary
                font.pointSize: ScreenTools.smallFontPointSize
            }
        }

        QGCLabel {
            anchors.centerIn: parent
            visible: root._drawsLine && !root._hasValues
            text: qsTr("Not reported")
            color: qgcPal.textSecondary
        }

        Rectangle {
            x: plot.width * (1 - root.cursorAgo / root.seconds)
            z: 2
            width: 1
            height: plot.height
            visible: root.cursorAgo >= 0
            color: qgcPal.textPrimary
        }

        HoverHandler {
            id: hover

            // A touch would hover too, and clear the cursor when it ends.
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
            onPointChanged: if (hovered) root.cursorMoved(root._agoAt(point.position.x))
            onHoveredChanged: if (!hovered) root.cursorMoved(-1)
        }

        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onTapped: eventPoint => {
                const ago = root._agoAt(eventPoint.position.x)
                const onCursor = root.cursorAgo >= 0 && Math.abs(ago - root.cursorAgo) * plot.width < root.seconds * ScreenTools.defaultFontPixelWidth * 2
                root.cursorMoved(onCursor ? -1 : ago)
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true

        QGCLabel {
            Layout.fillWidth: true
            text: qsTr("%n min ago", "", root.seconds / 60)
            color: qgcPal.textSecondary
            font.pointSize: ScreenTools.smallFontPointSize
        }

        QGCLabel {
            text: qsTr("Now")
            color: qgcPal.textSecondary
            font.pointSize: ScreenTools.smallFontPointSize
        }
    }
}
