import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// Map of the Log Viewer: the GPS path of the log at its flight altitude, in 2D or 3D, and the position the chart
/// cursor is at. Its view is its own: it is kept while the tab is hidden and never saved to the view the Fly and
/// Plan views share.
GeoMapView {
    id: root

    property var path: []                                       ///< QGeoCoordinates, see LogFileParser.gpsPath
    /// Point of the path at which the vehicle was on the ground, invalid when the log does not say: see
    /// LogFileParser.gpsGroundPoint
    property var groundPoint: QtPositioning.coordinate()
    property var markerCoordinate: QtPositioning.coordinate()   ///< Position at the chart cursor
    property bool markerVisible: false

    readonly property bool _hasPath: !!path && path.length >= 2
    readonly property bool _hasAltitude: _hasPath && !isNaN(path[0].altitude)
    // A path without altitudes has no place in 3D: it is drawn flat and the map stays in 2D
    readonly property var _drawnPath: {
        if (!_hasPath) {
            return []
        }
        return _hasAltitude ? path : path.map((point) => QtPositioning.coordinate(point.latitude, point.longitude, 0))
    }

    // DEM height minus logged AMSL at the ground point, so that the path is on the rendered terrain there even though
    // the DEM and the GPS altitude disagree (as the home terrain bias of the Fly View). A path without a ground point
    // is drawn at its logged altitude.
    property real _terrainBias: 0

    // How high the path goes over the ground: over its ground point, or over the terrain under its start for a log
    // which has none. That terrain is taken to be at sea level until its data has loaded.
    property real _pathHeight: 0
    property real _highestAltitude: NaN     // Of the path, kept so that terrain updates do not go through it again
    // The path is fitted from no nearer than this: a camera nearer to a path with little ground under it has the top
    // of the path over or behind it in 3D. A view the user moves to is theirs, and is not brought back. From this far, at the default 3D tilt, the top is at _pathTopViewFraction of the way from the middle of
    // the view to its upper edge. The height is in scene units, as the camera distance is.
    readonly property real _pathTopViewFraction: 0.8
    readonly property real _minCameraDistance: {
        const degrees = Math.PI / 180
        const tilt = camera.default3DTilt * degrees
        // Where the top of the path is seen from that far: this angle below the horizontal
        const topDepression = (Math.PI / 2) - tilt - (_pathTopViewFraction * camera.verticalFieldOfView * degrees / 2)
        return (_pathHeight * scene.verticalScale) / (Math.cos(tilt) - (Math.sin(tilt) * Math.tan(topDepression)))
    }

    property real _fitDistance: 0       // Camera distance which fits the ground under the path
    // The ground under the path is fitted no nearer than this zoom level: a path which goes nowhere on the ground
    // would be fitted from as near as the camera goes, past where map imagery usually has detail. A fixed value,
    // not the limit of the map provider in use.
    readonly property real _maxFitZoomLevel: 19
    // Camera distance this map last chose. The camera still at it has not been moved by the user, and follows the
    // path height as terrain data loads.
    property real _autoDistance: NaN

    property bool _fitPending: false
    readonly property bool _canFit: visible && width > 0 && height > 0

    function _updateTerrainBias() {
        _terrainBias = (_hasAltitude && groundPoint.isValid)
            ? surfaceModel.terrainDataHeightAt(groundPoint) - groundPoint.altitude
            : 0
    }

    function _updatePathHeight() {
        // The ground point of a new log can be set before its path has been gone through
        if (!_hasAltitude || isNaN(_highestAltitude)) {
            _pathHeight = 0
            return
        }
        const ground = groundPoint.isValid ? groundPoint.altitude : surfaceModel.terrainDataHeightAt(path[0])
        _pathHeight = Math.max(0, _highestAltitude - ground)
    }

    function _updateHighestAltitude() {
        let highest = NaN
        if (_hasAltitude) {
            highest = path[0].altitude
            for (let i = 1; i < path.length; i++) {
                highest = Math.max(highest, path[i].altitude)
            }
        }
        _highestAltitude = highest
    }

    function _setAutoDistance(distance) {
        camera.distance = distance
        _autoDistance = camera.distance
    }

    // The path height changed, with the ground point or the terrain data
    function _pathHeightUpdated() {
        _updatePathHeight()
        if (camera.distance === _autoDistance) {
            _setAutoDistance(Math.max(_fitDistance, _minCameraDistance))
        }
    }

    // Called once the bindings on the path have settled
    function _pathUpdated() {
        _autoDistance = NaN
        _updateTerrainBias()
        _updateHighestAltitude()
        _updatePathHeight()
        if (_hasPath && !_hasAltitude) {
            camera.mode = GeoMapCamera.Mode2D
            // The compass button and the gestures that would turn the map back north are off for this path
            camera.heading = 0
        }
        _fitPath()
    }

    // The camera cannot fit a region while the map has no size, as it is until its tab is first shown
    function _fitPath() {
        if (!_hasPath) {
            _fitPending = false
            return
        }
        if (!_canFit) {
            _fitPending = true
            return
        }
        _fitPending = false

        let minLat = path[0].latitude
        let maxLat = minLat
        let minLon = path[0].longitude
        let maxLon = minLon
        for (let i = 1; i < path.length; i++) {
            const point = path[i]
            minLat = Math.min(minLat, point.latitude)
            maxLat = Math.max(maxLat, point.latitude)
            minLon = Math.min(minLon, point.longitude)
            maxLon = Math.max(maxLon, point.longitude)
        }
        setVisibleRegion(QtPositioning.rectangle(QtPositioning.coordinate(maxLat, minLon),
                                                 QtPositioning.coordinate(minLat, maxLon)))
        // The fit is to the ground under the path only
        _fitDistance = Math.max(camera.distance, camera.distanceForZoomLevel(_maxFitZoomLevel))
        _setAutoDistance(Math.max(_fitDistance, _minCameraDistance))
    }

    allowGCSLocationCenter: false
    allowVehicleLocationCenter: false
    followOffscreenVehicle: false
    saveSharedView: false
    restoreSharedViewWhenShown: false
    showControls: !_hasPath || _hasAltitude
    // Without the controls there is no compass button to turn the map back north with
    rotationGesturesEnabled: showControls
    showScale: true

    onPathChanged: Qt.callLater(_pathUpdated)
    onGroundPointChanged: {
        _updateTerrainBias()
        _pathHeightUpdated()
    }

    on_CanFitChanged: {
        if (_canFit && _fitPending) {
            Qt.callLater(_fitPath)
        }
    }

    GeoMapPathRibbon {
        objectName: "logViewerMap_path"
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._drawnPath
        altitudeBias: root._terrainBias
        lineWidth: ScreenTools.defaultFontPixelHeight / 5
        lineColor: QGroundControl.globalPalette.colorRed
    }

    GeoMapItem {
        objectName: "logViewerMap_marker"
        scene: root.scene
        surfaceModel: root.surfaceModel
        width: ScreenTools.defaultFontPixelHeight * 1.2
        height: width
        anchorPoint: Qt.point(width / 2, height / 2)
        visible: root.markerVisible && root._hasPath && root.markerCoordinate.isValid
        altitudeMode: root._hasAltitude ? GeoMapItem.Absolute : GeoMapItem.ClampToGround
        coordinate: root._hasAltitude
            ? QtPositioning.coordinate(root.markerCoordinate.latitude, root.markerCoordinate.longitude,
                                       root.markerCoordinate.altitude + root._terrainBias)
            : root.markerCoordinate

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: QGroundControl.globalPalette.colorYellow
            border.color: "white"
            border.width: 2
        }
    }

    Connections {
        target: root.surfaceModel

        function onTerrainDataChanged() {
            root._updateTerrainBias()
            // Over a ground point the path height is that of the log alone
            if (!root.groundPoint.isValid) {
                root._pathHeightUpdated()
            }
        }
    }
}
