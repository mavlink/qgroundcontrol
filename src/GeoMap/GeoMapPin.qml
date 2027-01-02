/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtQuick.Shapes

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

import "GeoMapAltitude.js" as GeoMapAltitude

/// Google Maps-style teardrop marker anchored at its tip. Shows an inner dot
/// by default, or a short label or icon when one is set.
GeoMapItem {
    id: root

    property color color: qgcPal.mapIndicator
    property alias label: labelText.text
    property alias iconSource: icon.source
    property bool pickable: false   ///< The marker takes clicks and drags; false lets them through to the map
    property bool draggable: false  ///< The marker can be dragged; the map is not panned meanwhile
    property bool belowAnchor: false
    property real stemExtension: 0

    readonly property real _headRadius: width / 2
    readonly property real _headY: _headRadius - stemExtension

    // Tangent points where straight tail lines touch the head circle, so the
    // arc flows into the tail without a corner. Clamped: height <= 2 * head
    // radius has no tangent solution and would produce NaN geometry.
    readonly property real _tangentAngle: Math.acos(Math.min(1, _headRadius / (height - _headY)))
    readonly property real _tangentDX: _headRadius * Math.sin(_tangentAngle)
    readonly property real _tangentY: _headY + _headRadius * Math.cos(_tangentAngle)

    signal clicked()
    signal dragged(var coordinate)  ///< Position on the terrain the marker was dragged to

    width: ScreenTools.defaultFontPixelHeight * 1.25
    height: width * 1.4
    anchorPoint: Qt.point(width / 2, height)
    transformOrigin: Item.Bottom
    rotation: belowAnchor ? 180 : 0

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillColor: root.color

            startX: root.width / 2
            startY: root.height

            PathLine {
                x: root.width / 2 - root._tangentDX
                y: root._tangentY
            }
            PathArc {
                x: root.width / 2 + root._tangentDX
                y: root._tangentY
                radiusX: root._headRadius
                radiusY: root._headRadius
                useLargeArc: true
                direction: PathArc.Clockwise
            }
            PathLine {
                x: root.width / 2
                y: root.height
            }
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        y: root._headY - height / 2
        width: root._headRadius * 0.8
        height: width
        radius: width / 2
        color: Qt.darker(root.color, 1.5)
        visible: labelText.text === "" && icon.source.toString() === ""
    }

    QGCLabel {
        id: labelText

        objectName: "geoMapPinLabel"
        rotation: root.belowAnchor ? 180 : 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: root._headY - height / 2
        color: "white"
        font.bold: true
    }

    QGCColoredImage {
        id: icon

        rotation: root.belowAnchor ? 180 : 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: root._headY - height / 2
        width: root._headRadius * 1.4
        height: width
    }

    GeoMapMarkerMouseArea {
        anchors.fill: parent
        marker: root
        enabled: root.pickable
        draggable: root.draggable

        onMarkerClicked: root.clicked()
        onDragged: (target) => {
            const coordinate = GeoMapAltitude.groundCoordinateUnderCursor(root.scene, root.surfaceModel, target)
            if (coordinate.isValid) {
                root.dragged(coordinate)
            }
        }
    }
}
