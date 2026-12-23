pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The selected correction stream, shared by the GPS indicator and the RTK Corrections settings page.
QGCGroupBox {
    id: root

    property GPSCorrectionManager corrections: QGroundControl.gpsManager.corrections
    property Vehicle activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    property QmlObjectListModel vehicles: QGroundControl.multiVehicleManager.vehicles
    property bool activeVehicleStatusShown: false
    /// Keep the group visible while no correction source is configured.
    property bool showWhenInactive: true
    property bool showCoordinates: true
    property geoCoordinate gcsPosition: QGroundControl.positionManager.gcsPosition

    readonly property gpsCorrectionStream _selected: root.corrections.selectedStream
    readonly property bool _active: root.corrections.state !== GPSCorrectionManager.Inactive
    readonly property bool _fresh: root.corrections.state === GPSCorrectionManager.Fresh
    readonly property rtcmStationStatus _station: root.corrections.stationStatus
    readonly property geoCoordinate _basePosition: root.corrections.basePosition
    readonly property bool _baseKnown: root._fresh && root._basePosition.isValid
    readonly property string _udpInputError: root.corrections.udpInputError
    readonly property string _udpOutputError: root.corrections.udpOutputError
    readonly property string _casterError: root.corrections.casterError

    heading: qsTr("Corrections Status")
    visible: root.showWhenInactive || root._active || root._udpInputError !== "" || root._udpOutputError !== "" || root._casterError !== ""

    QGCPalette { id: qgcPal }

    function _heightText(meters: real): string {
        const units = QGroundControl.unitsConversion
        return qsTr("%1 %2").arg(units.metersToAppSettingsVerticalDistanceUnits(meters).toFixed(4))
                            .arg(units.appSettingsVerticalDistanceUnitsString)
    }

    LabelledLabel {
        objectName: "correctionsSelectedSource"
        label: qsTr("Source")
        labelText: root._fresh ? root.corrections.sourceName(root._selected.source)
                   //: No fresh correction stream is available yet
                   : root._active ? qsTr("Waiting") : qsTr("None")
    }

    GPSNoteLabel {
        id: highLatencyWarning
        objectName: "correctionsHighLatencyWarning"
        visible: root._fresh && root.corrections.activeLinkHighLatency
        text: qsTr("The active vehicle's primary link is marked High Latency. QGroundControl does not send corrections over this link.")
        warning: true
    }

    GPSNoteLabel {
        objectName: "correctionsNoVehicleOutput"
        visible: root._fresh && root.corrections.noVehicleOutput && !highLatencyWarning.visible
        text: qsTr("No vehicle link is eligible for corrections. Check the vehicle connection and correction destination.")
        warning: true
    }

    GPSNoteLabel {
        objectName: "correctionsLinkCapacityWarning"
        visible: root.corrections.linkCapacityWarning !== ""
        text: root.corrections.linkCapacityWarning
        warning: true
    }

    GPSNoteLabel {
        objectName: "correctionsSharedLinkWarning"
        visible: root.corrections.activeLinkShared
        text: qsTr("Other vehicles share the active vehicle's link and may also receive its corrections.")
        warning: true
    }

    // Stream endpoints can be long URLs, so they wrap anywhere.
    GPSWrappingRow {
        objectName: "correctionsSelectedStream"
        visible: root._fresh && root._selected.instanceId.length > 0
        label: qsTr("Stream")
        labelText: root._selected.instanceId
        labelWrapMode: Text.WrapAnywhere
    }

    LabelledLabel {
        objectName: "correctionsDataRate"
        visible: root._fresh
        label: qsTr("Data rate")
        //: %1 is a data size, such as 2.1KB; the label is a data rate per second
        labelText: qsTr("%1/s").arg(QGroundControl.bigSizeToString(root.corrections.selectedBytesPerSecond))
    }

    ColumnLayout {
        objectName: "correctionsMessageTypes"
        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelHeight / 4
        visible: root._fresh && messageChips.messageCounts.length > 0

        QGCLabel {
            text: qsTr("Message Types")
            font.pointSize: ScreenTools.smallFontPointSize
            color: qgcPal.colorGrey
        }

        RTCMMessageChips {
            id: messageChips
            objectName: "correctionsMessageChips"

            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
            messageCounts: root.corrections.messageCounts
        }
    }

    GPSWrappingRow {
        objectName: "correctionsStreamContent"
        visible: root._fresh && root.corrections.streamContent !== ""
        label: qsTr("Constellations")
        labelText: root.corrections.streamContent
        labelWrapMode: Text.Wrap
    }

    GPSNoteLabel {
        objectName: "correctionsStreamWarning"
        visible: root._fresh && root.corrections.streamWarning !== ""
        text: root.corrections.streamWarning
        warning: true
    }

    GPSWrappingRow {
        objectName: "correctionsStationId"
        visible: root._fresh && root._station.id >= 0
        label: root._station.nonPhysical ? qsTr("Station ID (computed base)") : qsTr("Station ID")
        //: %1 is the current RTCM station ID and %2 is the previous ID on this stream.
        labelText: root._station.previousId >= 0 ? qsTr("%1 (was %2)").arg(root._station.id).arg(root._station.previousId)
                                                 : String(root._station.id)
    }

    GPSNoteLabel {
        objectName: "correctionsBasePositionWarning"
        visible: root._baseKnown && root._station.positionChangeMeters >= 0
        warning: true
        text: {
            const units = QGroundControl.unitsConversion
            //: %1 is the station ID, %2 the 3D change in position, %3 the distance unit.
            return visible ? qsTr("Station %1 reported a position change of %2 %3. Check the base coordinates.")
                             .arg(root._station.id)
                             .arg(units.metersToAppSettingsHorizontalDistanceUnits(root._station.positionChangeMeters).toFixed(1))
                             .arg(units.appSettingsHorizontalDistanceUnitsString) : ""
        }
    }

    GPSWrappingRow {
        objectName: "correctionsBaseAge"
        visible: root._fresh && root._station.positionAgeSeconds >= 0
        label: qsTr("Base position age")
        labelText: root._baseKnown ? qsTr("%1 s").arg(root._station.positionAgeSeconds)
                                   : qsTr("Stale (%1 s)").arg(root._station.positionAgeSeconds)
    }

    GPSWrappingRow {
        objectName: "correctionsAntennaHeight"
        visible: root._baseKnown && root._station.antennaHeightMeters >= 0
        label: qsTr("Antenna height")
        labelText: visible ? root._heightText(root._station.antennaHeightMeters) : ""
    }

    LabelledLabel {
        objectName: "correctionsBaseLatitude"
        visible: root.showCoordinates && root._baseKnown
        label: qsTr("Base latitude")
        labelText: visible ? root._basePosition.latitude.toFixed(7) : ""
    }

    LabelledLabel {
        objectName: "correctionsBaseLongitude"
        visible: root.showCoordinates && root._baseKnown
        label: qsTr("Base longitude")
        labelText: visible ? root._basePosition.longitude.toFixed(7) : ""
    }

    GPSWrappingRow {
        objectName: "correctionsBaseEllipsoidHeight"
        visible: root.showCoordinates && root._baseKnown && Number.isFinite(root._basePosition.altitude)
        label: qsTr("Ellipsoid height (WGS84)")
        labelText: visible ? root._heightText(root._basePosition.altitude) : ""
    }

    GPSWrappingRow {
        objectName: "correctionsBaseDistance"
        labelWrapMode: Text.WrapAnywhere
        visible: root._baseKnown && root.gcsPosition.isValid
        label: qsTr("Base distance from GCS")
        labelText: {
            if (!visible) {
                return ""
            }
            const conversion = QGroundControl.unitsConversion
            const meters = root._basePosition.distanceTo(root.gcsPosition)
            //: %1 is the distance from the ground station to the base, %2 the horizontal distance unit.
            return qsTr("%1 %2").arg(conversion.metersToAppSettingsHorizontalDistanceUnits(meters).toFixed(0))
                                .arg(conversion.appSettingsHorizontalDistanceUnitsString)
        }
    }

    CorrectionsVehicles {
        corrections: root.corrections
        vehicles: root.vehicles
        rtkShownElsewhere: root.activeVehicleStatusShown ? root.activeVehicle : null
    }

    // Why the UDP RTCM input cannot listen, such as a port another program uses; the input keeps retrying.
    GPSNoteLabel {
        objectName: "correctionsUdpInputError"
        visible: root._udpInputError !== ""
        text: root._udpInputError
        warning: true
    }

    // Why the enabled UDP output forwards nothing, such as an invalid address or a loop into the UDP input.
    GPSNoteLabel {
        objectName: "correctionsUdpOutputError"
        visible: root._udpOutputError !== ""
        text: root._udpOutputError
        warning: true
    }

    GPSWrappingRow {
        objectName: "correctionsCasterClients"
        visible: root.corrections.casterListening
        //: Devices that receive corrections from QGroundControl's own NTRIP caster
        label: qsTr("NTRIP caster clients")
        labelText: root.corrections.casterClientCount.toString()
    }

    GPSNoteLabel {
        objectName: "correctionsCasterError"
        visible: root._casterError !== ""
        text: root._casterError
        warning: true
    }
}
