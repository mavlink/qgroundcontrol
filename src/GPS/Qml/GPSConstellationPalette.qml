import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The same key is used in the counts, signal levels and sky plot.
QGCPalette {
    id: root

    function nameOf(system: int): string {
        switch (system) {
        case GPSConstellation.GPS:     return qsTr("GPS")
        case GPSConstellation.GLONASS: return qsTr("GLONASS")
        case GPSConstellation.Galileo: return qsTr("Galileo")
        case GPSConstellation.BeiDou:  return qsTr("BeiDou")
        case GPSConstellation.QZSS:    return qsTr("QZSS")
        case GPSConstellation.SBAS:    return qsTr("SBAS")
        case GPSConstellation.NavIC:   return qsTr("NavIC")
        default:                       return qsTr("Other")
        }
    }

    function tint(system: int): color {
        switch (system) {
        case GPSConstellation.GPS:     return root.colorGreen
        case GPSConstellation.GLONASS: return root.colorRed
        case GPSConstellation.Galileo: return root.colorBlue
        case GPSConstellation.BeiDou:  return root.colorOrange
        case GPSConstellation.QZSS:    return root.colorYellow
        case GPSConstellation.SBAS:    return root.colorGrey
        case GPSConstellation.NavIC:   return root.colorYellowGreen
        default:                       return root.textSecondary
        }
    }

    function _prefix(system: int): string {
        switch (system) {
        case GPSConstellation.GPS:     return "G"
        case GPSConstellation.GLONASS: return "R"
        case GPSConstellation.Galileo: return "E"
        case GPSConstellation.BeiDou:  return "C"
        case GPSConstellation.QZSS:    return "J"
        case GPSConstellation.SBAS:    return "S"
        case GPSConstellation.NavIC:   return "I"
        default:                       return "?"
        }
    }

    function code(satellite: gpsSatellite): string {
        return root._prefix(satellite.constellation) + String(satellite.satelliteId).padStart(2, "0")
    }
}
