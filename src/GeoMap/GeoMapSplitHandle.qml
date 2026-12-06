import QtQuick

import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// "+" button halfway along the segment between two coordinates, for inserting a vertex there
GeoMapItem {
    id: root

    property var fromCoordinate
    property var toCoordinate

    signal clicked()

    coordinate: fromCoordinate.atDistanceAndAzimuth(fromCoordinate.distanceTo(toCoordinate) / 2,
                                                    fromCoordinate.azimuthTo(toCoordinate))
    width: splitIndicator.width
    height: splitIndicator.height
    anchorPoint: Qt.point(width / 2, height / 2)

    SplitIndicator {
        id: splitIndicator
        onClicked: root.clicked()
    }
}
