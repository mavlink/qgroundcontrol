pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// The selected RTCM station on the terrain and its baseline to the active vehicle.
Item {
    id: root

    required property GeoScene scene
    required property SurfacePatchModel surfaceModel
    required property bool isSatelliteMap
    property GPSCorrectionManager corrections: QGroundControl.gpsManager.corrections
    property Vehicle vehicle: QGroundControl.multiVehicleManager.activeVehicle
    property geoCoordinate vehiclePosition: root.vehicle?.coordinate ?? QtPositioning.coordinate()
    property bool pipMode: false
    property GeoMapItem launchPin: null
    readonly property bool placeLaunchBelow: _pinsOverlap && root.launchPin.y > pin.y
    readonly property real pinExtension: _pinsOverlap ? pin.width : 0
    readonly property var fitCoordinates: !root.vehicle && root._base.isValid ? [root._groundPoint] : linePath.coordinates

    readonly property geoCoordinate _base: root.visible && root.corrections.state === GPSCorrectionManager.Fresh
                                         ? root.corrections.basePosition : QtPositioning.coordinate()
    // The antenna's ellipsoid height is not a terrain elevation.
    property geoCoordinate _groundPoint
    readonly property LinkConfiguration _link: root.vehicle?.vehicleLinkManager?.primaryLinkConfiguration ?? null
    readonly property bool _communicationLost: root.vehicle?.vehicleLinkManager?.communicationLost ?? true
    readonly property geoCoordinate _vehicleCoordinate: root._base.isValid && root.vehicle && root._link && !root._communicationLost
                                                       && !root._link.highLatency && root._link.linkType !== LinkConfiguration.TypeLogReplay
                                                       ? root.vehiclePosition : QtPositioning.coordinate()
    property double _baselineRevision: -1
    readonly property Fact _baseline: root._baselineRevision === root.corrections.referenceRevision ? root.vehicle?.gps?.rtkBaseline ?? null : null
    readonly property bool _projected: linePath.projected && linePath.screenPoints.length === 2
    // Flip the lower pin around its tip so both labels remain legible at the actual coordinates.
    readonly property bool _pinsOverlap: pin.visible && pin.projected && root.launchPin && root.launchPin.visible && root.launchPin.projected
                                         && Math.abs(pin.x - root.launchPin.x) < pin.width && Math.abs(pin.y - root.launchPin.y) < pin.height

    function _updateGroundPoint() {
        _groundPoint = root._base.isValid && root.surfaceModel
            ? QtPositioning.coordinate(root._base.latitude, root._base.longitude, root.surfaceModel.terrainHeightAt(root._base))
            : QtPositioning.coordinate()
    }

    visible: !root.pipMode && QGroundControl.settingsManager.flyViewSettings.showRtkBaseStation.rawValue

    on_BaseChanged: _updateGroundPoint()
    onSurfaceModelChanged: _updateGroundPoint()
    onVehicleChanged: _baselineRevision = -1
    onCorrectionsChanged: _baselineRevision = -1
    on_CommunicationLostChanged: _baselineRevision = -1

    GeoMapProjectedPath {
        id: linePath

        objectName: "rtkBaseLine"
        scene: root.scene
        altitudeMode: GeoMapItem.Absolute
        coordinates: root._vehicleCoordinate.isValid ? [root._groundPoint, root._vehicleCoordinate] : []
    }

    Shape {
        objectName: "rtkBaseLineShape"
        visible: linePath.screenLines.length > 0

        ShapePath {
            strokeColor: QGroundControl.globalPalette.mapIndicator
            strokeWidth: ScreenTools.defaultFontPixelHeight / 7
            strokeStyle: ShapePath.DashLine
            fillColor: "transparent"

            PathMultiline { paths: linePath.screenLines }
        }
    }

    GeoMapPin {
        id: pin

        objectName: "rtkBaseMarker"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinate: root._base
        visible: root._base.isValid
        belowAnchor: root._pinsOverlap && !root.placeLaunchBelow
        stemExtension: root.pinExtension
        label: root.corrections.stationStatus.nonPhysical ? qsTr("V", "Virtual RTK reference station map label")
                                                          : qsTr("B", "Physical RTK base station map label")
    }

    QGCMapLabel {
        objectName: "rtkBaselineLabel"
        map: root
        // Leave room for the centered vehicle icon and the pin anchored at its tip.
        readonly property real markerRadius: Math.max(pin.height + pin.stemExtension, ScreenTools.defaultFontPixelHeight * 1.5)
        visible: text.length > 0 && root._projected
                 && (Math.abs(linePath.screenPoints[0].x - linePath.screenPoints[1].x) > width + 2 * markerRadius
                     || Math.abs(linePath.screenPoints[0].y - linePath.screenPoints[1].y) > height + 2 * markerRadius)
        x: root._projected ? (linePath.screenPoints[0].x + linePath.screenPoints[1].x - width) / 2 : 0
        y: root._projected ? (linePath.screenPoints[0].y + linePath.screenPoints[1].y - height) / 2 : 0
        text: root._baseline && Number.isFinite(root._baseline.value) ? root._baseline.valueString + " " + root._baseline.units : ""
        textFormat: Text.PlainText
    }

    Connections {
        target: root.surfaceModel
        function onTerrainHeightsChanged() { root._updateGroundPoint() }
    }

    Connections {
        target: root.vehicle?.gps ?? null
        function onRtkReported() {
            root._baselineRevision = root._communicationLost ? -1 : root.corrections.currentReferenceRevision()
        }
    }
}
