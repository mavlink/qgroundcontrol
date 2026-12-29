pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// Full-screen editor for a single offline map tile set: shows an existing set's region and info, or
/// defines and downloads a new one. North-locked 2D map: pan and zoom only.
GeoMapView {
    id: _map
    // The shared view is restored instead: the editor opens exactly where the Fly View map is
    allowGCSLocationCenter: false
    allowVehicleLocationCenter: false
    followOffscreenVehicle: false
    terrain: false
    rotationGesturesEnabled: false
    sharedHeading: false
    saveSharedView: false
    mapType: QGroundControl.mapEngineManager.chosenMap

    property var tileSet: null

    property var _settingsManager: QGroundControl.settingsManager
    property var _settings: _settingsManager.offlineMapsSettings

    property bool isMapInteractive: false
    property bool _showPreview: true
    property bool _defaultSet: tileSet && tileSet.defaultSet
    property real _margins: ScreenTools.defaultFontPixelWidth * 0.5

    property bool _saveRealEstate: ScreenTools.isTinyScreen || ScreenTools.isShortScreen
    property real _adjustableFontPointSize: _saveRealEstate ? ScreenTools.smallFontPointSize : ScreenTools.defaultFontPointSize

    property string _mapAdjustedColor: _map.isSatelliteMap ? "white" : "black"
    // Apart, as they come from different servers
    property bool _tooManyImageTiles: QGroundControl.mapEngineManager.imageTileCount > _maxTilesForDownload
    property bool _tooManyElevationTiles: QGroundControl.mapEngineManager.elevationTileCount > _maxElevationTilesForDownload
    property var _addNewSetViewObject: null

    readonly property real _minDownloadZoom: 1
    readonly property real _maxDownloadZoom: Math.min(20, QGroundControl.mapEngineManager.maximumZoom(mapType))
    readonly property real sliderTouchArea: ScreenTools.defaultFontPixelWidth * (ScreenTools.isTinyScreen ? 5 : (ScreenTools.isMobile ? 6 : 3))

    readonly property real _maxTilesForDownload: _settings.maxTilesForDownload.rawValue
    readonly property real _maxElevationTilesForDownload: _settings.maxElevationTilesForDownload.rawValue

    QGCPalette { id: qgcPal }

    Component.onCompleted: {
        QGroundControl.mapEngineManager.loadTileSets()
        resetMapToDefaults()
        handleChanges()
    }

    function _countText(count: real): string { return Number(count).toLocaleString(Qt.locale(), "f", 0) }

    function handleChanges() {
        if (isMapInteractive && _addNewSetViewObject) {
            const xr = Math.round(_map.width) - 1  // Must be within boundaries of visible map
            const yr = Math.round(_map.height) - 1 // Must be within boundaries of visible map
            const c0 = _map.toCoordinate(Qt.point(0, 0), false /* clipToViewPort */)
            const c1 = _map.toCoordinate(Qt.point(xr, yr), false /* clipToViewPort */)
            // Zoomed all the way out, a corner can miss the mercator world entirely (sky pick)
            if (!c0.isValid || !c1.isValid) {
                return
            }
            QGroundControl.mapEngineManager.updateForCurrentView(c0.longitude, c0.latitude, c1.longitude, c1.latitude, _addNewSetViewObject.sliderMinZoom.value, _addNewSetViewObject.sliderMaxZoom.value, mapType)
        }
    }

    function addNewSet() {
        mapType = QGroundControl.mapEngineManager.chosenMap
        // The view picks another map if this one cannot be downloaded
        _addNewSetViewObject = addNewSetViewComponent.createObject(_map)
        isMapInteractive = true
        resetMapToDefaults()
        handleChanges()
    }

    function showInfo() {
        isMapInteractive = false
        if (!tileSet.defaultSet) {
            // Elevation tiles are not pictures: their area is shown on the flight map
            if (!tileSet.elevation) {
                mapType = tileSet.mapTypeStr
            }
            //-- Delineate Set Region
            const x0 = tileSet.topleftLon
            const x1 = tileSet.bottomRightLon
            const y0 = tileSet.topleftLat
            const y1 = tileSet.bottomRightLat
            // The outline is drawn with each edge unwrapped the short way around the world (see
            // DrapedPolygonGeometry.worldRing): midpoints keep the north and south edges of a set
            // 180 degrees or wider on its own region instead of the complementary strip
            let spanEast = ((x1 - x0) % 360 + 360) % 360
            if (spanEast === 0 && x1 !== x0) {
                spanEast = 360  // a full-world set, not an empty one
            }
            const segments = Math.floor(spanEast / 180) + 1
            const ring = [QtPositioning.coordinate(y0, x0)]
            for (let i = 1; i < segments; i++) {
                let xNorth = x0 + (spanEast * i) / segments
                if (xNorth > 180) {
                    xNorth -= 360
                }
                ring.push(QtPositioning.coordinate(y0, xNorth))
            }
            ring.push(QtPositioning.coordinate(y0, x1))
            ring.push(QtPositioning.coordinate(y1, x1))
            for (let i = segments - 1; i >= 1; i--) {
                let xSouth = x0 + (spanEast * i) / segments
                if (xSouth > 180) {
                    xSouth -= 360
                }
                ring.push(QtPositioning.coordinate(y1, xSouth))
            }
            ring.push(QtPositioning.coordinate(y1, x0))
            mapBoundary.coordinates = ring
            mapBoundary.visible = true
            _map.setVisibleRegion(QtPositioning.rectangle(QtPositioning.coordinate(y0, x0), QtPositioning.coordinate(y1, x1)))
        }
        infoViewComponent.createObject(_map)
    }

    function resetMapToDefaults() {
        _map.center = QGroundControl.flightMapPosition
        _map.zoomLevel = QGroundControl.flightMapZoom
    }

    GeoMapDrapedArea {
        id: mapBoundary
        objectName: "offlineMapEditor_boundary"
        scene: _map.scene
        surfaceModel: _map.surfaceModel
        fillColor: Qt.rgba(1, 0, 0, 0.05)
        strokeColor: "red"
        strokeWidth: 2
        visible: false
    }

    // Connections, not onCenterChanged/onZoomLevelChanged handlers: a handler declared here would
    // override GeoMapView's own handler for the same signal, which is what moves the camera
    Connections {
        target: _map
        function onMapTypeChanged() { _map.handleChanges() }
        function onCenterChanged() { _map.handleChanges() }
        function onZoomLevelChanged() { _map.handleChanges() }
        function onWidthChanged() { _map.handleChanges() }
        function onHeightChanged() { _map.handleChanges() }
    }

    MapScale {
        objectName: "offlineMapEditor_mapScale"
        anchors.leftMargin: ScreenTools.defaultFontPixelWidth / 2
        anchors.bottomMargin: anchors.leftMargin + _map.attributionHeight
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        mapControl: _map
    }

    //-----------------------------------------------------------------
    //-- Show Set Info
    Component {
        id: infoViewComponent

        Rectangle {
            id: infoView
            anchors.margins: ScreenTools.defaultFontPixelHeight
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: tileInfoColumn.width + ScreenTools.defaultFontPixelWidth * 2
            height: tileInfoColumn.height + ScreenTools.defaultFontPixelHeight * 2
            color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.85)
            radius: ScreenTools.defaultFontPixelWidth * 0.5

            property bool _extraButton: !_map._defaultSet && _map.tileSet && !_map.tileSet.complete && _map.tileSet.downloadable

            property real _labelWidth: ScreenTools.defaultFontPixelWidth * 10
            property real _valueWidth: ScreenTools.defaultFontPixelWidth * 14
            Column {
                id: tileInfoColumn
                spacing: ScreenTools.defaultFontPixelHeight * 0.5
                anchors.centerIn: parent
                QGCLabel {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    wrapMode: Text.WordWrap
                    text: _map.tileSet ? _map.tileSet.name : ""
                    font.pointSize: _map._saveRealEstate ? ScreenTools.defaultFontPointSize : ScreenTools.mediumFontPointSize
                    horizontalAlignment: Text.AlignHCenter
                    visible: _map._defaultSet
                }
                QGCTextField {
                    id: editSetName
                    objectName: "offlineMapEditor_infoSetName"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    visible: !_map._defaultSet
                    text: _map.tileSet ? _map.tileSet.name : ""
                }
                QGCLabel {
                    objectName: "offlineMapEditor_infoMapType"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    wrapMode: Text.WordWrap
                    text: {
                        if (_map.tileSet) {
                            if (_map.tileSet.defaultSet)
                                return qsTr("System Wide Tile Cache")
                            else
                                return "(" + _map.tileSet.mapTypeStr + ")"
                        } else
                            return ""
                    }
                    horizontalAlignment: Text.AlignHCenter
                }
                //-- Tile Sets
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map.tileSet && !_map._defaultSet
                    QGCLabel { text: qsTr("Zoom Levels:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoZoomLevels"; text: _map.tileSet ? (_map.tileSet.minZoom + " - " + _map.tileSet.maxZoom) : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !_map._defaultSet
                    QGCLabel { text: qsTr("Total:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoTotal"; text: (_map.tileSet ? _map.tileSet.totalTileCountStr : "") + " (" + (_map.tileSet ? _map.tileSet.totalTilesSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map.tileSet && !_map._defaultSet && _map.tileSet.uniqueTileCount > 0
                    QGCLabel { text: qsTr("Unique:"); width: infoView._labelWidth }
                    QGCLabel { text: (_map.tileSet ? _map.tileSet.uniqueTileCountStr : "") + " (" + (_map.tileSet ? _map.tileSet.uniqueTileSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }

                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map.tileSet && !_map._defaultSet && !_map.tileSet.complete
                    QGCLabel { text: qsTr("Downloaded:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoDownloaded"; text: (_map.tileSet ? _map.tileSet.savedTileCountStr : "") + " (" + (_map.tileSet ? _map.tileSet.savedTileSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map.tileSet && !_map._defaultSet && !_map.tileSet.complete && _map.tileSet.errorCount > 0
                    QGCLabel { text: qsTr("Error Count:"); width: infoView._labelWidth }
                    QGCLabel { text: _map.tileSet ? _map.tileSet.errorCountStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                QGCLabel {
                    objectName: "offlineMapEditor_infoWaiting"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    wrapMode: Text.WordWrap
                    text: qsTr("The server asked to wait. The download goes on by itself.")
                    horizontalAlignment: Text.AlignHCenter
                    visible: _map.tileSet && _map.tileSet.waitingForServer
                }
                //-- Default Tile Set
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map._defaultSet
                    QGCLabel { text: qsTr("Size:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoDefaultSize"; text: _map.tileSet ? _map.tileSet.savedTileSizeStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _map._defaultSet
                    QGCLabel { text: qsTr("Tile Count:"); width: infoView._labelWidth }
                    QGCLabel { text: _map.tileSet ? _map.tileSet.savedTileCountStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    QGCButton {
                        objectName: "offlineMapEditor_resumeButton"
                        text: qsTr("Resume Download")
                        visible: _map.tileSet && infoView._extraButton && !_map.tileSet.downloading
                        width: ScreenTools.defaultFontPixelWidth * 16
                        onClicked: _map.tileSet.resumeDownloadTask()
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_cancelDownloadButton"
                        text: qsTr("Cancel Download")
                        visible: _map.tileSet && infoView._extraButton && _map.tileSet.downloading
                        width: ScreenTools.defaultFontPixelWidth * 16
                        onClicked: _map.tileSet.cancelDownloadTask()
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_deleteButton"
                        text: qsTr("Delete")
                        width: ScreenTools.defaultFontPixelWidth * (infoView._extraButton ? 6 : 10)
                        onClicked: deleteConfirmationDialogFactory.open()
                        // A set that the user created may never get a tile, as with a wrong address of its map
                        enabled: _map.tileSet && (!_map._defaultSet || _map.tileSet.uniqueTileCount > 0)
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_infoOkButton"
                        text: qsTr("Ok")
                        width: ScreenTools.defaultFontPixelWidth * (infoView._extraButton ? 6 : 10)
                        visible: !_map._defaultSet
                        enabled: editSetName.text !== ""
                        onClicked: {
                            // The set is gone if a terrain data version change deleted it meanwhile
                            if (_map.tileSet && editSetName.text !== _map.tileSet.name) {
                                QGroundControl.mapEngineManager.renameTileSet(_map.tileSet, editSetName.text)
                            }
                            _map.destroy()
                        }
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_infoCloseButton"
                        text: _map._defaultSet ? qsTr("Close") : qsTr("Cancel")
                        width: ScreenTools.defaultFontPixelWidth * (infoView._extraButton ? 6 : 10)
                        onClicked: _map.destroy()
                    }
                }
            }
        }
    }

    /// Small north-locked 2D map that previews a fixed zoom level at the main map's center
    component ZoomPreviewMap: GeoMap {
        id: previewMap

        property real zoomLevel: 1
        property string label

        // MapScale/QGCMapLabel contract
        readonly property bool isSatelliteMap: _map.isSatelliteMap

        function toCoordinate(point, clipToViewPort) {
            return surfaceCoordinateAt(point)
        }

        // The preview camera is driven, not shared: pinned to the main map's center at its own fixed
        // zoom. A hidden preview is left alone — its surface would rebuild patches and fetch imagery.
        function _syncCamera() {
            if (!visible) {
                return
            }
            camera.center = _map.center
            camera.distance = camera.distanceForZoomLevel(zoomLevel)
        }

        terrain: false
        mapType: _map.mapType
        rotationGesturesEnabled: false
        showGCSLocation: false
        followOffscreenVehicle: false
        visible: _map._showPreview

        onZoomLevelChanged: _syncCamera()

        // Shown again: snap back to wherever the main map moved meanwhile
        onVisibleChanged: {
            if (visible) {
                _syncCamera()
            }
        }

        MapScale {
            anchors.leftMargin: ScreenTools.defaultFontPixelWidth / 2
            anchors.bottomMargin: anchors.leftMargin
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            mapControl: previewMap
        }

        Rectangle {
            anchors.fill: parent
            border.color: _map._mapAdjustedColor
            color: "transparent"

            QGCMapLabel {
                anchors.centerIn: parent
                map: previewMap
                text: previewMap.label
            }
            MouseArea {
                anchors.fill: parent
                // The map pan DragHandler would otherwise take over past the drag threshold and move
                // the pinned camera off the download region (see GeoMapMarkerMouseArea); the wheel
                // would likewise reach the map's zoom handler
                preventStealing: true
                onWheel: (wheel) => {
                    wheel.accepted = true
                }
                onClicked: _map._showPreview = false
            }
        }

        Connections {
            target: _map
            function onCenterChanged() { previewMap._syncCamera() }
        }

        Connections {
            target: previewMap.camera
            function onViewportSizeChanged() { previewMap._syncCamera() }
        }

        Component.onCompleted: _syncCamera()
    }

    Component {
        id: addNewSetViewComponent

        Item {
            id: addNewSetView
            anchors.fill: parent

            property var sliderMinZoom: minZoomSlider
            property var sliderMaxZoom: maxZoomSlider

            Column {
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: _map._margins
                anchors.left: parent.left
                spacing: _map._margins

                QGCButton {
                    objectName: "offlineMapEditor_showPreviewsButton"
                    text: qsTr("Show zoom previews")
                    visible: !_map._showPreview
                    onClicked: _map._showPreview = !_map._showPreview
                }

                ZoomPreviewMap {
                    id: minZoomPreview
                    objectName: "offlineMapEditor_minZoomPreview"
                    width: addNewSetView.width / 4
                    height: addNewSetView.height / 4
                    zoomLevel: minZoomSlider.value
                    label: qsTr("Min Zoom: %1").arg(minZoomSlider.value)
                }

                ZoomPreviewMap {
                    id: maxZoomPreview
                    objectName: "offlineMapEditor_maxZoomPreview"
                    width: minZoomPreview.width
                    height: minZoomPreview.height
                    zoomLevel: maxZoomSlider.value
                    label: qsTr("Max Zoom: %1").arg(maxZoomSlider.value)
                }
            }

            Rectangle {
                anchors.margins: ScreenTools.defaultFontPixelWidth
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                width: ScreenTools.defaultFontPixelWidth * (ScreenTools.isTinyScreen ? 24 : 28)
                height: Math.min(parent.height - (anchors.margins * 2), addNewSetFlickable.y + addNewSetColumn.height + addNewSetLabel.anchors.margins)
                color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.85)
                radius: ScreenTools.defaultFontPixelWidth * 0.5

                //-- Eat mouse events
                DeadMouseArea {
                    anchors.fill: parent
                }

                QGCLabel {
                    id: addNewSetLabel
                    anchors.margins: ScreenTools.defaultFontPixelHeight / 2
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    wrapMode: Text.WordWrap
                    text: qsTr("Add New Set")
                    font.pointSize: _map._saveRealEstate ? ScreenTools.defaultFontPointSize : ScreenTools.mediumFontPointSize
                    horizontalAlignment: Text.AlignHCenter
                }

                QGCFlickable {
                    id: addNewSetFlickable
                    objectName: "offlineMapEditor_flickable"
                    anchors.leftMargin: ScreenTools.defaultFontPixelWidth
                    anchors.rightMargin: anchors.leftMargin
                    anchors.topMargin: ScreenTools.defaultFontPixelWidth / 3
                    anchors.bottomMargin: anchors.topMargin
                    anchors.top: addNewSetLabel.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    clip: true
                    contentHeight: addNewSetColumn.height

                    Column {
                        id: addNewSetColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        spacing: ScreenTools.defaultFontPixelHeight * (ScreenTools.isTinyScreen ? 0.25 : 0.5)

                        Column {
                            spacing: ScreenTools.isTinyScreen ? 0 : ScreenTools.defaultFontPixelHeight * 0.25
                            anchors.left: parent.left
                            anchors.right: parent.right
                            QGCLabel { text: qsTr("Name:") }
                            QGCTextField {
                                id: setName
                                objectName: "offlineMapEditor_setName"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                Component.onCompleted: text = QGroundControl.mapEngineManager.getUniqueName()
                                onTextChanged: duplicateName.visible = false
                                Connections {
                                    target: QGroundControl.mapEngineManager
                                    function onTileSetsChanged() { setName.text = QGroundControl.mapEngineManager.getUniqueName() }
                                }
                            }
                        }

                        Column {
                            spacing: ScreenTools.isTinyScreen ? 0 : ScreenTools.defaultFontPixelHeight * 0.25
                            anchors.left: parent.left
                            anchors.right: parent.right
                            QGCLabel {
                                text: qsTr("Map type:")
                                visible: !_map._saveRealEstate
                            }
                            QGCComboBox {
                                id: mapCombo
                                objectName: "offlineMapEditor_mapTypeCombo"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                model: QGroundControl.mapEngineManager.mapList
                                onActivated: (index) => {
                                    _map.mapType = textAt(index)
                                }
                                Component.onCompleted: {
                                    let index = mapCombo.find(_map.mapType)
                                    if (index === -1) {
                                        // Its provider does not allow it, or it is the map of imported tiles, which has none to download
                                        index = 0
                                        _map.mapType = textAt(index)
                                    }
                                    mapCombo.currentIndex = index
                                }
                            }
                            QGCCheckBox {
                                objectName: "offlineMapEditor_fetchElevation"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                text: qsTr("Fetch elevation data")
                                checked: QGroundControl.mapEngineManager.fetchElevation
                                onClicked: {
                                    QGroundControl.mapEngineManager.fetchElevation = checked
                                    _map.handleChanges()
                                }
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: zoomColumn.height + ScreenTools.defaultFontPixelHeight * 0.5
                            color: qgcPal.window
                            border.color: qgcPal.textPrimary
                            radius: ScreenTools.defaultFontPixelWidth * 0.5

                            Column {
                                id: zoomColumn
                                spacing: ScreenTools.isTinyScreen ? 0 : ScreenTools.defaultFontPixelHeight * 0.5
                                anchors.margins: ScreenTools.defaultFontPixelHeight * 0.25
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right

                                QGCLabel {
                                    text: qsTr("Min/Max Zoom Levels")
                                    font.pointSize: _map._adjustableFontPointSize
                                    anchors.horizontalCenter: parent.horizontalCenter
                                }

                                Slider {
                                    id: minZoomSlider
                                    objectName: "offlineMapEditor_minZoomSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: _map.sliderTouchArea * 1.25
                                    from: _map._minDownloadZoom
                                    to: _map._maxDownloadZoom
                                    stepSize: 1
                                    live: true
                                    // Also when a map ends at another zoom level, which limits the value but not the setting
                                    onToChanged: value = _map._settings.minZoomLevelDownload.rawValue
                                    Component.onCompleted: value = _map._settings.minZoomLevelDownload.rawValue
                                    onMoved: {
                                        _map._settings.minZoomLevelDownload.rawValue = value
                                        if (_map._settings.maxZoomLevelDownload.rawValue < value) {
                                            _map._settings.maxZoomLevelDownload.rawValue = value
                                        }
                                    }
                                    onValueChanged: {
                                        if (minZoomSlider.value > maxZoomSlider.value) {
                                            maxZoomSlider.value = minZoomSlider.value
                                        }
                                        _map.handleChanges()
                                    }
                                    handle: Rectangle {
                                        x: minZoomSlider.leftPadding + minZoomSlider.visualPosition * (minZoomSlider.availableWidth - width)
                                        y: minZoomSlider.topPadding + minZoomSlider.availableHeight * 0.5 - height * 0.5
                                        implicitWidth: _map.sliderTouchArea
                                        implicitHeight: _map.sliderTouchArea
                                        radius: _map.sliderTouchArea * 0.5
                                        color: qgcPal.windowCard
                                        border.width: 1
                                        border.color: qgcPal.textPrimary
                                        Label {
                                            text: minZoomSlider.value
                                            anchors.centerIn: parent
                                            font.family: ScreenTools.normalFontFamily
                                            font.pointSize: ScreenTools.smallFontPointSize
                                            color: qgcPal.textPrimary
                                        }
                                    }
                                } // Slider - min zoom

                                Slider {
                                    id: maxZoomSlider
                                    objectName: "offlineMapEditor_maxZoomSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: _map.sliderTouchArea * 1.25
                                    from: _map._minDownloadZoom
                                    to: _map._maxDownloadZoom
                                    stepSize: 1
                                    live: true
                                    // Also when a map ends at another zoom level, which limits the value but not the setting
                                    onToChanged: value = _map._settings.maxZoomLevelDownload.rawValue
                                    Component.onCompleted: value = _map._settings.maxZoomLevelDownload.rawValue
                                    onMoved: {
                                        _map._settings.maxZoomLevelDownload.rawValue = value
                                        if (_map._settings.minZoomLevelDownload.rawValue > value) {
                                            _map._settings.minZoomLevelDownload.rawValue = value
                                        }
                                    }
                                    onValueChanged: {
                                        if (maxZoomSlider.value < minZoomSlider.value) {
                                            minZoomSlider.value = maxZoomSlider.value
                                        }
                                        _map.handleChanges()
                                    }
                                    handle: Rectangle {
                                        x: maxZoomSlider.leftPadding + maxZoomSlider.visualPosition * (maxZoomSlider.availableWidth - width)
                                        y: maxZoomSlider.topPadding + maxZoomSlider.availableHeight * 0.5 - height * 0.5
                                        implicitWidth: _map.sliderTouchArea
                                        implicitHeight: _map.sliderTouchArea
                                        radius: _map.sliderTouchArea * 0.5
                                        color: qgcPal.windowCard
                                        border.width: 1
                                        border.color: qgcPal.textPrimary
                                        Label {
                                            text: maxZoomSlider.value
                                            anchors.centerIn: parent
                                            font.family: ScreenTools.normalFontFamily
                                            font.pointSize: ScreenTools.smallFontPointSize
                                            color: qgcPal.textPrimary
                                        }
                                    }
                                } // Slider - max zoom

                                GridLayout {
                                    columns: 2
                                    rowSpacing: ScreenTools.isTinyScreen ? 0 : ScreenTools.defaultFontPixelHeight * 0.5
                                    QGCLabel {
                                        text: qsTr("Tile Count:")
                                        font.pointSize: _map._adjustableFontPointSize
                                    }
                                    QGCLabel {
                                        objectName: "offlineMapEditor_tileCount"
                                        text: QGroundControl.mapEngineManager.tileCountStr
                                        font.pointSize: _map._adjustableFontPointSize
                                    }

                                    QGCLabel {
                                        text: qsTr("Est Size:")
                                        font.pointSize: _map._adjustableFontPointSize
                                    }
                                    QGCLabel {
                                        objectName: "offlineMapEditor_tileSize"
                                        text: QGroundControl.mapEngineManager.tileSizeStr
                                        font.pointSize: _map._adjustableFontPointSize
                                    }
                                }
                            } // Column - Zoom info
                        } // Rectangle - Zoom info

                        QGCLabel {
                            objectName: "offlineMapEditor_tooManyTiles"
                            text: qsTr("Too many map tiles: %1, the limit is %2").arg(_map._countText(QGroundControl.mapEngineManager.imageTileCount)).arg(_map._countText(_map._maxTilesForDownload))
                            visible: _map._tooManyImageTiles
                            color: qgcPal.errorText
                            wrapMode: Text.WordWrap
                            horizontalAlignment: Text.AlignHCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                        }

                        QGCLabel {
                            objectName: "offlineMapEditor_tooManyElevationTiles"
                            text: qsTr("Too many elevation tiles: %1, the limit is %2").arg(_map._countText(QGroundControl.mapEngineManager.elevationTileCount)).arg(_map._countText(_map._maxElevationTilesForDownload))
                            visible: _map._tooManyElevationTiles
                            color: qgcPal.errorText
                            wrapMode: Text.WordWrap
                            horizontalAlignment: Text.AlignHCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                        }

                        QGCLabel {
                            id: duplicateName
                            objectName: "offlineMapEditor_duplicateName"
                            text: qsTr("Tile set with this name already exists")
                            visible: false
                            color: qgcPal.errorText
                            anchors.horizontalCenter: parent.horizontalCenter
                        }

                        Row {
                            id: addButtonRow
                            spacing: ScreenTools.defaultFontPixelWidth
                            anchors.horizontalCenter: parent.horizontalCenter
                            QGCButton {
                                objectName: "offlineMapEditor_downloadButton"
                                text: qsTr("Download")
                                width: (addNewSetColumn.width * 0.5) - (addButtonRow.spacing * 0.5)
                                enabled: !_map._tooManyImageTiles && !_map._tooManyElevationTiles && setName.text.length > 0
                                onClicked: {
                                    if (QGroundControl.mapEngineManager.findName(setName.text)) {
                                        duplicateName.visible = true
                                    } else {
                                        QGroundControl.mapEngineManager.startDownload(setName.text, _map.mapType)
                                        _map.destroy()
                                    }
                                }
                            }
                            QGCButton {
                                objectName: "offlineMapEditor_cancelButton"
                                text: qsTr("Cancel")
                                width: (addNewSetColumn.width * 0.5) - (addButtonRow.spacing * 0.5)
                                onClicked: _map.destroy()
                            }
                        }
                    }
                }
            }
        }
    }

    CenterMapDropButton {
        id: centerMapButton
        topMargin: 0
        anchors.margins: _map._margins
        anchors.left: parent.left
        anchors.top: parent.top
        map: _map
        showMission: false
        visible: _map._addNewSetViewObject
    }

    QGCPopupDialogFactory {
        id: deleteConfirmationDialogFactory

        dialogComponent: deleteConfirmationDialogComponent
    }

    Component {
        id: deleteConfirmationDialogComponent

        QGCSimpleMessageDialog {
            title: qsTr("Confirm Delete")
            // The set is gone if a terrain data version change deleted it while this was open
            text: {
                if (!_map.tileSet) {
                    return ""
                }
                if (_map.tileSet.defaultSet) {
                    return qsTr("This will delete all tiles that are not in a tile set you have created yourself.\n\nIs this really what you want?")
                }
                return qsTr("Delete %1 and all its tiles.\n\nIs this really what you want?").arg(_map.tileSet.name)
            }
            buttons: Dialog.Yes | Dialog.No

            onAccepted: {
                if (_map.tileSet) {
                    QGroundControl.mapEngineManager.deleteTileSet(_map.tileSet)
                }
                _map.destroy()
            }
        }
    }
}
