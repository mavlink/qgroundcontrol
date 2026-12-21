pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl

GPSNoteLabel {
    id: root

    required property rtkBaseSite site
    property bool showCoordinates: true
    property bool showAccuracy: false

    function _height(meters: real): string {
        const units = QGroundControl.unitsConversion
        return qsTr("%1 %2").arg(units.metersToAppSettingsVerticalDistanceUnits(meters).toFixed(4)).arg(units.appSettingsVerticalDistanceUnitsString)
    }

    warning: site.altitude < -1000 || site.antennaAltitude > 10000
    text: {
        if (!visible) {
            return ""
        }
        const lines = []
        if (showCoordinates) {
            lines.push(qsTr("Latitude %1").arg(site.latitude.toFixed(9)))
            lines.push(qsTr("Longitude %1").arg(site.longitude.toFixed(9)))
            if (site.antennaHeight > 0) {
                lines.push(qsTr("Mark ellipsoid height (WGS84) %1").arg(root._height(site.altitude)))
                lines.push(qsTr("Antenna height above mark %1").arg(root._height(site.antennaHeight)))
            }
        }
        lines.push(qsTr("Antenna ellipsoid height (WGS84) %1").arg(root._height(site.antennaAltitude)))
        if (showAccuracy) {
            const units = QGroundControl.unitsConversion
            lines.push(qsTr("Accuracy %1 %2").arg(units.metersToAppSettingsHorizontalDistanceUnits(site.accuracy).toFixed(2)).arg(units.appSettingsHorizontalDistanceUnitsString))
        }
        if (warning) {
            lines.push(qsTr("Unusual base height. Check the coordinates and units."))
        }
        return lines.join("\n")
    }
}
