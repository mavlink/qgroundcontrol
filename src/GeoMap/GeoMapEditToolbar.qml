import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap

/// Toolbar of the tools that edit a shape on a GeoMapView (see GeoMapPolygonVisuals and GeoMapPolylineVisuals), at
/// the top of the part of the map the view's own tools leave free. The tools are its children, laid out in a row.
/// The row scrolls sideways in a flickable named after the toolbar: its objectName followed by "Flickable".
Rectangle {
    id: root

    property var mapView                    ///< GeoMapView the toolbar is shown on
    default property alias tools: toolbarRow.data

    readonly property real _margins: ScreenTools.defaultFontPixelWidth / 2
    readonly property rect _viewport: mapView ? MapViewportTools.viewportRect(mapView) : Qt.rect(0, 0, 0, 0)

    parent: mapView
    z: QGroundControl.zOrderWidgets
    x: _viewport.x + (_viewport.width - width) / 2
    y: _viewport.y + _margins
    width: Math.min(toolbarRow.implicitWidth + (_margins * 2), _viewport.width)
    height: toolbarRow.implicitHeight + (_margins * 2)
    radius: _margins
    color: QGroundControl.globalPalette.toolbarBackground

    // Scrolls sideways when the map is too narrow for the tools
    QGCFlickable {
        objectName: root.objectName + "Flickable"
        x: root._margins
        y: root._margins
        width: root.width - (root._margins * 2)
        height: toolbarRow.implicitHeight
        flickableDirection: Flickable.HorizontalFlick
        contentWidth: toolbarRow.implicitWidth
        contentHeight: height

        RowLayout {
            id: toolbarRow
            spacing: root._margins
        }
    }
}
