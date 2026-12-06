pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl.GeoMap

/// GeoMap counterpart of CorridorScanMapVisual: the corridor boundary lines and, while the item is being edited, the
/// editable centerline with the polyline tools, on top of the Survey-style transects and entry/exit markers of
/// GeoMapTransectStyleVisuals. The boundaries and the centerline are draped over the terrain like the area.
GeoMapTransectStyleVisuals {
    id: corridorVisuals

    // A corridor boundary is a ring that ends on its first vertex
    function _isRing(boundary) {
        const first = boundary[0]
        const last = boundary[boundary.length - 1]
        return boundary.length > 3 && first.latitude === last.latitude && first.longitude === last.longitude
    }

    polygonInteractive: false
    hideMapPolygon: polylineVisuals.dragging
    // The area polygon joins holes to its outer boundary with zero-width bridges, so its outline is drawn
    // from the corridor boundaries instead to keep the bridges hidden.
    polygonBorderWidth: 0
    // The bridges also keep the polygon from being filled around its holes: the area is the outer boundary and
    // the holes themselves. Not for a single pass, without a width: its only boundary is the centerline, which
    // encloses no corridor even when it closes on itself.
    areaRings: (corridorVisuals.item.corridorWidth.rawValue > 0 && corridorVisuals.item.corridorBoundaries.length > 0
                && corridorVisuals.item.corridorBoundaries.every(boundary => corridorVisuals._isRing(boundary)))
               ? corridorVisuals.item.corridorBoundaries : []

    Repeater {
        model: corridorVisuals.item.corridorBoundaries

        GeoMapPolyline {
            required property var modelData

            scene: corridorVisuals.scene
            surfaceModel: corridorVisuals.surfaceModel
            coordinates: modelData
            strokeColor: "black"
            strokeWidth: 1
            node3DOpacity: corridorVisuals.node3DOpacity
            visible: !corridorVisuals.hideMapPolygon
        }
    }

    GeoMapPolylineVisuals {
        id: polylineVisuals

        scene: corridorVisuals.scene
        surfaceModel: corridorVisuals.surfaceModel
        mapPolyline: corridorVisuals.item.corridorPolyline
        mapView: corridorVisuals.mapView
        interactive: corridorVisuals.draggable
        node3DOpacity: corridorVisuals.node3DOpacity
        visible: corridorVisuals.item.isCurrentItem
    }
}
