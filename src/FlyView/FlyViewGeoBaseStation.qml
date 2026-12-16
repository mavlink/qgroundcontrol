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

    readonly property geoCoordinate _base: root.visible && root.corrections.state === GPSCorrectionManager.Fresh
                                         ? root.corrections.basePosition : QtPositioning.coordinate()
    readonly property LinkConfiguration _link: root.vehicle?.vehicleLinkManager?.primaryLinkConfiguration ?? null
    readonly property geoCoordinate _vehicleCoordinate: root._base.isValid && root.vehicle && root._link
                                                       && !root._link.highLatency && root._link.linkType !== LinkConfiguration.TypeLogReplay
                                                       ? root.vehicle.coordinate : QtPositioning.coordinate()
    readonly property Fact _baseline: root.vehicle?.gps?.rtkBaseline ?? null
    readonly property bool _projected: linePath.projected && linePath.screenPoints.length === 2

    visible: !root.pipMode && QGroundControl.settingsManager.flyViewSettings.showRtkBaseStation.rawValue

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
        visible: root._projected && !!root._baseline && Number.isFinite(root._baseline.value)
        x: root._projected ? (linePath.screenPoints[0].x + linePath.screenPoints[1].x - width) / 2 : 0
        y: root._projected ? (linePath.screenPoints[0].y + linePath.screenPoints[1].y - height) / 2 : 0
        text: visible && root._baseline ? root._baseline.valueString + " " + root._baseline.units : ""
        textFormat: Text.PlainText
    }
}
