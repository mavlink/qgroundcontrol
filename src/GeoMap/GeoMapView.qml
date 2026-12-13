import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// GeoMap with the interface the views and map controls are written against: center, zoomLevel,
/// toCoordinate/fromCoordinate, setVisibleRegion, isSatelliteMap, ...
/// It also keeps the map view shared with the other views (QGroundControl.flightMapPosition/flightMapZoom/
/// flightMapHeading) and can show the camera controls and map scale itself. The 2D/3D mode and the tilt are each
/// view's own. Views add their own content on top.
GeoMap {
    id: root

    // Writable: assignments move the camera, camera moves are echoed back
    property var center
    property real zoomLevel: 0

    /// false: the zoom is neither restored from nor saved to the shared view, and survives resizes untouched.
    /// For a map that has its own zoom, such as a small picture-in-picture one.
    property bool sharedZoom: true

    /// false: the heading is neither restored from nor saved to the shared view, as sharedZoom for the zoom. The
    /// shared heading applies again when this is set back.
    property bool sharedHeading: true

    /// false: camera moves are never saved back to the shared view (QGroundControl.flightMapPosition/Zoom/Heading);
    /// the shared view is still restored when the map opens. For a map that must not disturb the view of the other
    /// views, such as the offline maps editor.
    property bool saveSharedView: true

    /// false: the shared view is restored when the map is created only, not each time it is shown again. For a map
    /// that keeps its own view while hidden, such as the Log Viewer's on a tab.
    property bool restoreSharedViewWhenShown: true

    /// Camera controls (2D/3D toggle and compass), optionally followed by the map scale, at the top left
    property bool showControls: false
    property bool showScale: false
    property real controlsLeftMargin: ScreenTools.defaultFontPixelWidth * 0.75
    property real controlsTopMargin: ScreenTools.defaultFontPixelWidth * 0.75

    // Extra offset for overlays painted above the map by the containing view
    // (for example the Fly View toolbar). The offline banner starts below the
    // map's own control row and this inset.
    property real bannerTopInset: 0

    // Views whose map is too small for a wrapping notice (e.g. picture-in-picture)
    // can hide the banner entirely; the offline state remains in the settings UI.
    property bool showOfflineBanner: true

    /// A polygon or polyline on this map is being traced with its tools: map clicks add its vertices
    property bool tracing: false

    readonly property bool isSatelliteMap: mapType.indexOf("Satellite") > -1 || mapType.indexOf("Hybrid") > -1

    /// GCS position for the map controls (CenterMapDropButton)
    readonly property var gcsPosition: QGroundControl.positionManager.gcsPosition

    // Breaks the center/zoomLevel <-> camera cycle: camera moves echo into them and must not be written back
    property bool _echoingCamera: false

    // Screen point -> coordinate of the rendered terrain surface under it, invalid on a sky pick.
    // clipToViewPort is accepted for the callers written with it and ignored: every caller passes false.
    function toCoordinate(point, clipToViewPort) {
        return root.surfaceCoordinateAt(point)
    }

    // Coordinate -> screen point; an invalid or behind-the-camera coordinate projects off-screen.
    // clipToViewPort is ignored as in toCoordinate.
    function fromCoordinate(coordinate, clipToViewPort) {
        const screenPos = root.scene.screenPositionFor(coordinate)
        return (screenPos === undefined) ? Qt.point(-1, -1) : screenPos
    }

    // MapFitFunctions contract
    function setVisibleRegion(region) {
        root.fitToRegion(region)
    }

    // CenterMapDropButton contract
    function centerToSpecifiedLocation() {
        specifyMapPositionDialogFactory.open()
    }

    // Zoom level to distance depends on the viewport size, so this also runs on every resize
    function _applyZoomLevel() {
        if (!_viewportValid()) {
            return
        }
        root.camera.distance = root.camera.distanceForZoomLevel(root.zoomLevel)
    }

    function _viewportValid() {
        const size = root.camera.viewportSize
        return size.width > 0 && size.height > 0
    }

    function _echoCameraCenter() {
        _echoingCamera = true
        center = root.camera.center
        _echoingCamera = false
    }

    function _echoCameraZoom() {
        if (!_viewportValid()) {
            return
        }
        _echoingCamera = true
        zoomLevel = root.camera.zoomLevelForDistance(root.camera.distance)
        _echoingCamera = false
    }

    function _restoreSharedView() {
        root.camera.center = QGroundControl.flightMapPosition
        if (sharedZoom) {
            zoomLevel = QGroundControl.flightMapZoom
        }
        if (sharedHeading) {
            root.camera.heading = QGroundControl.flightMapHeading
        }
    }

    onCenterChanged: {
        if (_echoingCamera || !center || !center.isValid) {
            return
        }
        root.camera.center = center
    }

    onZoomLevelChanged: {
        if (!_echoingCamera) {
            _applyZoomLevel()
        }
    }

    onVisibleChanged: {
        if (visible && restoreSharedViewWhenShown) {
            _restoreSharedView()
        }
    }

    // Back from a map with its own zoom: the shared zoom applies again
    onSharedZoomChanged: {
        if (sharedZoom) {
            zoomLevel = QGroundControl.flightMapZoom
        }
    }

    // Back from a map with its own heading: the shared heading applies again
    onSharedHeadingChanged: {
        if (sharedHeading) {
            root.camera.heading = QGroundControl.flightMapHeading
        }
    }

    Connections {
        target: root.camera

        function onCenterChanged() {
            root._echoCameraCenter()
            // Hidden: don't overwrite the position another view is sharing
            if (root.visible && root.saveSharedView) {
                QGroundControl.flightMapPosition = root.camera.center
            }
        }

        function onDistanceChanged() {
            root._echoCameraZoom()
            if (root.visible && root.saveSharedView && root.sharedZoom && root._viewportValid()) {
                QGroundControl.flightMapZoom = root.zoomLevel
            }
        }

        function onHeadingChanged() {
            if (root.visible && root.saveSharedView && root.sharedHeading) {
                QGroundControl.flightMapHeading = root.camera.heading
            }
        }

        function onVerticalFieldOfViewChanged() {
            root._echoCameraZoom()
        }

        function onViewportSizeChanged() {
            if (root.sharedZoom) {
                root._applyZoomLevel()
            } else {
                root._echoCameraZoom()
            }
        }
    }

    Loader {
        id: mapControlsLoader
        x: root.controlsLeftMargin
        y: root.controlsTopMargin
        z: 1  // Above the content that views add, so a marker under a control does not take its clicks
        active: root.showControls || root.showScale
        visible: !ScreenTools.isTinyScreen

        sourceComponent: Row {
            spacing: ScreenTools.defaultFontPixelWidth * 0.75

            GeoMapControls {
                geoMap: root
                visible: root.showControls
            }

            MapScale {
                anchors.verticalCenter: parent.verticalCenter
                mapControl: root
                autoHide: true
                // The scale is ill-defined under the 3D tilt; isTopDown keeps it hidden until the 3D->2D tilt animation lands
                visible: root.showScale && root.camera.mode === GeoMapCamera.Mode2D && root.camera.isTopDown
            }
        }
    }

    Rectangle {
        id: offlineBanner
        objectName: "mapOfflineBanner"
        z: 2
        visible: root.showOfflineBanner && !QGroundControl.mapEngineManager.networkAvailable
        anchors.top: parent.top
        // Stay below the compass/2D-3D/scale row instead of covering it. When the
        // row is hidden, its implicit height is zero and only the margin applies.
        anchors.topMargin: root.bannerTopInset + root.controlsTopMargin
                           + (mapControlsLoader.visible && mapControlsLoader.item ? mapControlsLoader.item.height : 0)
                           + ScreenTools.defaultFontPixelHeight * 0.5
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.max(0, Math.min(parent.width - ScreenTools.defaultFontPixelWidth * 4,
                                    offlineLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 2))
        height: offlineLabel.contentHeight + ScreenTools.defaultFontPixelHeight
        radius: ScreenTools.defaultFontPixelWidth / 2
        color: qgcPal.windowCard
        border.width: 1
        border.color: qgcPal.borderSubtle

        QGCPalette {
            id: qgcPal
            colorGroupEnabled: true
        }

        QGCLabel {
            id: offlineLabel
            anchors.centerIn: parent
            width: parent.width - ScreenTools.defaultFontPixelWidth * 2
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: qgcPal.textPrimary
            text: qsTr("No network connection. Only cached map tiles are available.")
        }
    }

    QGCPopupDialogFactory {
        id: specifyMapPositionDialogFactory
        dialogComponent: specifyMapPositionDialogComponent
    }

    Component {
        id: specifyMapPositionDialogComponent

        EditPositionDialog {
            title: qsTr("Specify Position")
            coordinate: root.center
            onCoordinateChanged: root.center = coordinate
        }
    }

    Component.onCompleted: {
        _restoreSharedView()
        _echoCameraCenter()
        _echoCameraZoom()
    }
}
