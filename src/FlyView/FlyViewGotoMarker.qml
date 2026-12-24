import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// The guided Go To location: its marker, and for a fixed-wing vehicle in forward flight the loiter circle around it.
Item {
    id: root

    required property GeoScene scene
    required property SurfacePatchModel surfaceModel
    property Vehicle vehicle: QGroundControl.multiVehicleManager.activeVehicle
    property real vehicleAltitude: NaN                  ///< Display altitude of the vehicle; Go To holds it
    readonly property alias indicator: gotoLocationItem ///< Guided-action map indicator (show, hide, actionConfirmed, actionCancelled)

    // GoTo Location forward flight circle visuals
    GeoMapCircleVisuals {
        id: fwdFlightGotoMapCircle
        objectName: "flyViewFwdFlightGotoCircle"
        scene: root.scene
        surfaceModel: root.surfaceModel
        mapCircle: _fwdFlightGotoCircleModel
        radiusLabelVisible: true
        // Only the radius is editable, not the position
        centerDragHandleVisible: false
        // Loiter happens at the goto altitude (carried in the center coordinate)
        altitudeMode: !isNaN(_fwdFlightGotoCircleModel.center.altitude) ? GeoMapItem.Absolute : GeoMapItem.ClampToGround
        // PX4 ignores the commanded loiter radius (flies NAV_LOITER_RAD), so the circle size is unknown
        visible: gotoLocationItem.visible && root.vehicle &&
                 !root.vehicle.px4Firmware &&
                 root.vehicle.inFwdFlight &&
                 !root.vehicle.orbitActive

        property alias coordinate: _fwdFlightGotoCircleModel.center
        property alias radius: _fwdFlightGotoCircleModel.radius
        property alias clockwiseRotation: _fwdFlightGotoCircleModel.clockwiseRotation

        Component.onCompleted: globals.guidedControllerFlyView.fwdFlightGotoMapCircle = this

        Binding {
            target: _fwdFlightGotoCircleModel
            property: "center"
            value: gotoLocationItem.coordinate
        }

        function startLoiterRadiusEdit() {
            _fwdFlightGotoCircleModel.interactive = true
        }

        // Called when loiter edit is confirmed
        function actionConfirmed() {
            _fwdFlightGotoCircleModel.interactive = false
            _fwdFlightGotoCircleModel._commitRadius()
        }

        // Called when loiter edit is cancelled
        function actionCancelled() {
            _fwdFlightGotoCircleModel.interactive = false
            _fwdFlightGotoCircleModel._restoreRadius()
        }

        QGCMapCircle {
            id: _fwdFlightGotoCircleModel
            interactive: false
            showRotation: true
            clockwiseRotation: true

            property real _defaultLoiterRadius: QGroundControl.settingsManager.flyViewSettings.forwardFlightGoToLocationLoiterRad.rawValue
            property real _committedRadius

            onCenterChanged: {
                // Don't commit the radius in case this operation is undone
                radius.rawValue = _defaultLoiterRadius
            }

            Component.onCompleted: {
                radius.rawValue = _defaultLoiterRadius
                _commitRadius()
            }

            function _commitRadius() {
                _committedRadius = radius.rawValue
            }

            function _restoreRadius() {
                radius.rawValue = _committedRadius
            }
        }
    }

    // GoTo Location visuals
    GeoMapMissionLabel {
        id: gotoLocationItem
        objectName: "flyViewGotoLocation"
        scene: root.scene
        surfaceModel: root.surfaceModel
        visible: false
        checked: true
        label: qsTr("Go here", "Go to location waypoint")
        // Goto holds the vehicle's current altitude, so render there in 3D
        altitudeMode: isNaN(coordinate.altitude) ? GeoMapItem.ClampToGround : GeoMapItem.Absolute

        readonly property bool inGotoFlightMode: root.vehicle ? root.vehicle.flightMode === root.vehicle.gotoFlightMode : false

        property var _committedCoordinate: null

        onInGotoFlightModeChanged: {
            if (!inGotoFlightMode && gotoLocationItem.visible) {
                // Hide goto indicator when vehicle falls out of guided mode
                hide()
            }
        }

        function show(coord) {
            gotoLocationItem.coordinate = QtPositioning.coordinate(coord.latitude, coord.longitude, root.vehicleAltitude)
            gotoLocationItem.visible = true
        }

        function hide() {
            gotoLocationItem.visible = false
        }

        function actionConfirmed() {
            _commitCoordinate()

            // Commit the new radius which possibly changed
            fwdFlightGotoMapCircle.actionConfirmed()

            // We leave the indicator visible. The handling for onInGuidedModeChanged will hide it.
        }

        function actionCancelled() {
            _restoreCoordinate()

            // Also restore the loiter radius
            fwdFlightGotoMapCircle.actionCancelled()
        }

        function _commitCoordinate() {
            // Must deep copy
            _committedCoordinate = QtPositioning.coordinate(coordinate.latitude, coordinate.longitude, coordinate.altitude)
        }

        function _restoreCoordinate() {
            if (_committedCoordinate) {
                coordinate = _committedCoordinate
            } else {
                hide()
            }
        }
    }
}
