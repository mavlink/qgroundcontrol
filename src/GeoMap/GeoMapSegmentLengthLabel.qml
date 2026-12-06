import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// The length of the segment between two coordinates, shown halfway along it: the edges of a shape while one of its
/// vertices is dragged
GeoMapItem {
    id: root

    property var fromCoordinate
    property var toCoordinate

    readonly property real distance: fromCoordinate.distanceTo(toCoordinate)

    coordinate: fromCoordinate.atDistanceAndAzimuth(distance / 2, fromCoordinate.azimuthTo(toCoordinate))
    width: lengthLabel.implicitWidth
    height: lengthLabel.implicitHeight
    anchorPoint: Qt.point(width / 2, height / 2)

    QGCLabel {
        id: lengthLabel
        color: "white"
        style: Text.Outline
        styleColor: "black"
        text: QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnits(root.distance).toFixed(1) + " "
              + QGroundControl.unitsConversion.appSettingsHorizontalDistanceUnitsString
    }
}
