pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// Ground projection of the selected RTCM station and its baseline to the active vehicle.
Item {
    id: root

    required property GeoScene scene
    required property SurfacePatchModel surfaceModel
    required property bool isSatelliteMap
    property GPSCorrectionManager corrections: QGroundControl.gpsManager.corrections
    property Vehicle vehicle: QGroundControl.multiVehicleManager.activeVehicle
    property bool pipMode: false
    readonly property alias coordinates: linePath.coordinates

    readonly property geoCoordinate _base: root.visible && root.corrections.state === GPSCorrectionManager.Fresh
                                         ? root.corrections.basePosition : QtPositioning.coordinate()
    readonly property LinkConfiguration _link: root.vehicle?.vehicleLinkManager?.primaryLinkConfiguration ?? null
    readonly property bool _communicationLost: root.vehicle?.vehicleLinkManager?.communicationLost ?? true
    readonly property geoCoordinate _vehicleCoordinate: root._base.isValid && root.vehicle && root._link && !root._communicationLost
                                                       && !root._link.highLatency && root._link.linkType !== LinkConfiguration.TypeLogReplay
                                                       ? root.vehicle.coordinate : QtPositioning.coordinate()
    property bool _baselineCurrent: false
    readonly property Fact _baseline: root._baselineCurrent ? root.vehicle?.gps?.rtkBaseline ?? null : null
    readonly property bool _projected: linePath.projected && linePath.screenPoints.length === 2

    visible: !root.pipMode && QGroundControl.settingsManager.flyViewSettings.showRtkBaseStation.rawValue

    onVehicleChanged: _baselineCurrent = false
    on_CommunicationLostChanged: _baselineCurrent = false

    Connections {
        target: root.corrections
        function onReferenceChanged() { root._baselineCurrent = false }
    }

    Connections {
        target: root.vehicle?.gps ?? null
        function onRtkReported() { root._baselineCurrent = !root._communicationLost }
    }

    GeoMapProjectedPath {
        id: linePath

        objectName: "rtkBaseLine"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._vehicleCoordinate.isValid ? [root._base, root._vehicleCoordinate] : []
    }

    Shape {
        visible: root._projected

        ShapePath {
            strokeColor: QGroundControl.globalPalette.mapIndicator
            strokeWidth: ScreenTools.defaultFontPixelHeight / 7
            strokeStyle: ShapePath.DashLine
            fillColor: "transparent"

            PathPolyline { path: linePath.screenPoints }
        }
    }

    GeoMapPin {
        id: pin

        objectName: "rtkBaseMarker"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinate: root._base
        visible: root._base.isValid
        label: qsTr("B", "RTK base station map label")
    }

    QGCMapLabel {
        objectName: "rtkBaselineLabel"
        map: root
        // Leave room for the centered vehicle icon and the pin anchored at its tip.
        readonly property real markerRadius: Math.max(pin.height, ScreenTools.defaultFontPixelHeight * 1.5)
        visible: text.length > 0 && root._projected
                 && (Math.abs(linePath.screenPoints[0].x - linePath.screenPoints[1].x) > width + 2 * markerRadius
                     || Math.abs(linePath.screenPoints[0].y - linePath.screenPoints[1].y) > height + 2 * markerRadius)
        x: root._projected ? (linePath.screenPoints[0].x + linePath.screenPoints[1].x - width) / 2 : 0
        y: root._projected ? (linePath.screenPoints[0].y + linePath.screenPoints[1].y - height) / 2 : 0
        text: root._baseline && Number.isFinite(root._baseline.value) ? root._baseline.valueString + " " + root._baseline.units : ""
        textFormat: Text.PlainText
    }
}
