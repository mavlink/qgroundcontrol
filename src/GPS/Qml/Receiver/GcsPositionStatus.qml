pragma ComponentBehavior: Bound

import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls
import QGroundControl.GPS

QGCGroupBox {
    id: root
    heading: qsTr("GCS Position")

    /// Offer the source selector; read-only summaries show only the source in use.
    property bool sourceEditable: true
    property bool showCoordinates: true
    /// The receivers' own status, with their satellites, is beside this one.
    property bool receiversShownElsewhere: false

    property geoCoordinate gcsPosition: root._positionManager.gcsPosition
    /// In meters; unknown when negative or not finite.
    property real horizontalAccuracy: root._positionManager.gcsPositionHorizontalAccuracy

    readonly property PositionManager _positionManager: QGroundControl.positionManager
    readonly property Fact _headingOffset: QGroundControl.settingsManager.rtkSettings.gcsHeadingOffset
    readonly property bool _antennaHeading: root._positionManager.gcsHeadingSource === PositionManager.HeadingSource.Antennas

    function _headingSourceName(source: int): string {
        switch (source) {
        case PositionManager.HeadingSource.Antennas:
            return qsTr("GNSS antennas")
        case PositionManager.HeadingSource.Course:
            return qsTr("direction of travel")
        case PositionManager.HeadingSource.Compass:
            return qsTr("compass")
        }
        return ""
    }

    LabelledFactComboBox {
        objectName: "gcsPositionSource"
        visible: root.sourceEditable
        label: qsTr("Source")
        fact: QGroundControl.settingsManager.rtkSettings.gcsPositionSource
    }

    GPSWrappingRow {
        objectName: "gcsPositionSelectedSource"
        label:     qsTr("Using")
        labelText: root._positionManager.selectedSourceName
    }

    GPSWrappingRow {
        objectName: "gcsPositionSourceStatus"
        label:     qsTr("Status")
        labelText: root._positionManager.sourceStatusText
    }

    GPSWrappingRow {
        objectName: "gcsPositionSatellites"
        visible:   labelText !== ""
                   && !(root.receiversShownElsewhere && root._positionManager.selectedSource === PositionManager.SelectedSource.Receiver)
        label:     qsTr("Satellites")
        labelText: root._positionManager.satellitesText
    }

    LabelledLabel {
        visible:   root.showCoordinates && root.gcsPosition.isValid
        label:     qsTr("Latitude")
        labelText: root.gcsPosition.latitude.toFixed(7)
    }

    LabelledLabel {
        visible:   root.showCoordinates && root.gcsPosition.isValid
        label:     qsTr("Longitude")
        labelText: root.gcsPosition.longitude.toFixed(7)
    }

    LabelledLabel {
        objectName: "gcsHorizontalAccuracy"
        visible:   root.showCoordinates && root.gcsPosition.isValid
                   && Number.isFinite(root.horizontalAccuracy) && root.horizontalAccuracy >= 0
        label:     qsTr("Horizontal accuracy")
        labelText: QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnitsString(root.horizontalAccuracy, 2)
    }

    GPSWrappingRow {
        objectName: "gcsHeading"
        visible:   root.showCoordinates && Number.isFinite(root._positionManager.gcsHeading)
        label:     qsTr("Heading")
        labelText: qsTr("%1° (%2)").arg(root._positionManager.gcsHeading.toFixed(1)).arg(root._headingSourceName(root._positionManager.gcsHeadingSource))
    }

    LabelledFactTextField {
        objectName: "gcsHeadingOffset"
        visible: root.sourceEditable && (root._antennaHeading || root._headingOffset.rawValue !== 0)
        label: root._headingOffset.label
        fact: root._headingOffset
    }
}
