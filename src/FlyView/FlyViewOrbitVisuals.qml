import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// Orbit on the map: the circle placed for a guided orbit before it is confirmed, and the orbit the vehicle reports
/// while it flies one.
Item {
    id: root

    required property GeoScene scene
    required property SurfacePatchModel surfaceModel
    property Vehicle vehicle: QGroundControl.multiVehicleManager.activeVehicle
    property real vehicleAltitude: NaN              ///< Display altitude of the vehicle, which the orbit holds
    property bool gotoMarkerShown: false            ///< The Go To marker takes the place of the orbit center label
    readonly property alias indicator: orbitMapCircle ///< Guided-action map indicator (show, hide, actionConfirmed, actionCancelled)

    // Deadbanded copy of vehicleAltitude so live-bound orbit visuals don't
    // rebuild their ring geometry on every sub-meter telemetry altitude tick
    property real _fuzzyVehicleAltitude: NaN

    readonly property real _fuzzyAltitudeDeadbandMeters: 1

    function _updateFuzzyVehicleAltitude() {
        if (isNaN(root.vehicleAltitude)) {
            root._fuzzyVehicleAltitude = NaN
        } else if (isNaN(root._fuzzyVehicleAltitude) || Math.abs(root.vehicleAltitude - root._fuzzyVehicleAltitude) > root._fuzzyAltitudeDeadbandMeters) {
            root._fuzzyVehicleAltitude = root.vehicleAltitude
        }
    }

    // A NaN altitude leaves the coordinate 2D
    function _withFuzzyAltitude(coord) {
        return QtPositioning.coordinate(coord.latitude, coord.longitude, root._fuzzyVehicleAltitude)
    }

    onVehicleChanged: {
        _fuzzyVehicleAltitude = NaN
        _updateFuzzyVehicleAltitude()
    }
    onVehicleAltitudeChanged: _updateFuzzyVehicleAltitude()
    Component.onCompleted: _updateFuzzyVehicleAltitude()

    // Orbit editing visuals
    GeoMapCircleVisuals {
        id: orbitMapCircle
        objectName: "flyViewOrbitCircle"
        scene: root.scene
        surfaceModel: root.surfaceModel
        mapCircle: _orbitCircleModel
        altitudeMode: !isNaN(_orbitCircleModel.center.altitude) ? GeoMapItem.Absolute : GeoMapItem.ClampToGround
        visible: false

        property alias center: _orbitCircleModel.center
        property alias clockwiseRotation: _orbitCircleModel.clockwiseRotation
        readonly property real defaultRadius: 30

        Connections {
            target: QGroundControl.multiVehicleManager
            function onActiveVehicleChanged(activeVehicle) {
                if (!activeVehicle) {
                    orbitMapCircle.visible = false
                }
            }
        }

        function show(coord) {
            _orbitCircleModel.radius.rawValue = defaultRadius
            _orbitCircleModel.center = QtPositioning.coordinate(coord.latitude, coord.longitude, root.vehicleAltitude)
            orbitMapCircle.visible = true
        }

        function hide() {
            orbitMapCircle.visible = false
        }

        function actionConfirmed() {
            // Live orbit status is handled by telemetry so we hide here and telemetry will show again.
            hide()
        }

        function actionCancelled() {
            hide()
        }

        function radius() {
            return _orbitCircleModel.radius.rawValue
        }

        Component.onCompleted: globals.guidedControllerFlyView.orbitMapCircle = orbitMapCircle

        QGCMapCircle {
            id: _orbitCircleModel
            interactive: true
            radius.rawValue: 30
            showRotation: true
            clockwiseRotation: true
        }
    }

    // Orbit telemetry visuals. ORBIT_EXECUTION_STATUS carries no altitude, so
    // render at the vehicle's altitude (the vehicle flies on this ring)
    GeoMapCircle {
        id: orbitTelemetryCircle
        scene: root.scene
        surfaceModel: root.surfaceModel
        center: root.vehicle ? root._withFuzzyAltitude(root.vehicle.orbitMapCircle.center) : QtPositioning.coordinate()
        radiusMeters: root.vehicle ? root.vehicle.orbitMapCircle.radius.rawValue : 0
        altitudeMode: (center && !isNaN(center.altitude)) ? GeoMapItem.Absolute : GeoMapItem.ClampToGround
        visible: root.vehicle ? root.vehicle.orbitActive : false
    }

    GeoMapMissionLabel {
        id: orbitCenterIndicator
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinate: root.vehicle ? root._withFuzzyAltitude(root.vehicle.orbitMapCircle.center) : QtPositioning.coordinate()
        altitudeMode: isNaN(coordinate.altitude) ? GeoMapItem.ClampToGround : GeoMapItem.Absolute
        visible: orbitTelemetryCircle.visible && !root.gotoMarkerShown
        checked: true
        label: qsTr("Orbit", "Orbit waypoint")
    }
}
