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
    mapType: _fmSettings.mapProvider.rawValue + " " + _fmSettings.mapType.rawValue

    property var tileSet: null

    property var _settingsManager: QGroundControl.settingsManager
    property var _settings: _settingsManager.offlineMapsSettings
    property var _fmSettings: _settingsManager.flightMapSettings

    property bool isMapInteractive: false
    property bool _showPreview: true
    property bool _defaultSet: tileSet && tileSet.defaultSet
    property real _margins: ScreenTools.defaultFontPixelWidth * 0.5

    property bool _saveRealEstate: ScreenTools.isTinyScreen || ScreenTools.isShortScreen
    property real _adjustableFontPointSize: _saveRealEstate ? ScreenTools.smallFontPointSize : ScreenTools.defaultFontPointSize

    property string _mapAdjustedColor: _map.isSatelliteMap ? "white" : "black"
    property bool _tooManyTiles: QGroundControl.mapEngineManager.tileCount > _maxTilesForDownload
    property var _addNewSetViewObject: null

    readonly property real _minDownloadZoom: 1
    readonly property real _maxDownloadZoom: 20
    readonly property real sliderTouchArea: ScreenTools.defaultFontPixelWidth * (ScreenTools.isTinyScreen ? 5 : (ScreenTools.isMobile ? 6 : 3))

    readonly property int _maxTilesForDownload: _settings.maxTilesForDownload.rawValue

    QGCPalette { id: qgcPal }

    Component.onCompleted: {
        QGroundControl.mapEngineManager.loadTileSets()
        resetMapToDefaults()
        handleChanges()
    }

    Connections {
        target: QGroundControl.mapEngineManager
        function onErrorMessageChanged() { errorDialogFactory.open() }
    }

    function handleChanges() {
        if (isMapInteractive && _addNewSetViewObject) {
            var xr = Math.round(_map.width) - 1  // Must be within boundaries of visible map
            var yr = Math.round(_map.height) - 1 // Must be within boundaries of visible map
            var c0 = _map.toCoordinate(Qt.point(0, 0), false /* clipToViewPort */)
            var c1 = _map.toCoordinate(Qt.point(xr, yr), false /* clipToViewPort */)
            // Zoomed all the way out, a corner can miss the mercator world entirely (sky pick)
            if (!c0.isValid || !c1.isValid) {
                return
            }
            QGroundControl.mapEngineManager.updateForCurrentView(c0.longitude, c0.latitude, c1.longitude, c1.latitude, _addNewSetViewObject.sliderMinZoom.value, _addNewSetViewObject.sliderMaxZoom.value, mapType)
        }
    }

    function addNewSet() {
        _addNewSetViewObject = addNewSetViewComponent.createObject(_map)
        isMapInteractive = true
        mapType = _fmSettings.mapProvider.rawValue + " " + _fmSettings.mapType.rawValue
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
            var x0 = tileSet.topleftLon
            var x1 = tileSet.bottomRightLon
            var y0 = tileSet.topleftLat
            var y1 = tileSet.bottomRightLat
            // The outline is drawn with each edge unwrapped the short way around the world (see
            // DrapedPolygonGeometry.worldRing): midpoints keep the north and south edges of a set
            // 180 degrees or wider on its own region instead of the complementary strip
            var spanEast = ((x1 - x0) % 360 + 360) % 360
            if (spanEast === 0 && x1 !== x0) {
                spanEast = 360  // a full-world set, not an empty one
            }
            var segments = Math.floor(spanEast / 180) + 1
            var ring = [QtPositioning.coordinate(y0, x0)]
            for (var i = 1; i < segments; i++) {
                var xNorth = x0 + (spanEast * i) / segments
                if (xNorth > 180) {
                    xNorth -= 360
                }
                ring.push(QtPositioning.coordinate(y0, xNorth))
            }
            ring.push(QtPositioning.coordinate(y0, x1))
            ring.push(QtPositioning.coordinate(y1, x1))
            for (i = segments - 1; i >= 1; i--) {
                var xSouth = x0 + (spanEast * i) / segments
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
        function onMapTypeChanged() { handleChanges() }
        function onCenterChanged() { handleChanges() }
        function onZoomLevelChanged() { handleChanges() }
        function onWidthChanged() { handleChanges() }
        function onHeightChanged() { handleChanges() }
    }

    MapScale {
        objectName: "offlineMapEditor_mapScale"
        anchors.leftMargin: ScreenTools.defaultFontPixelWidth / 2
        anchors.bottomMargin: anchors.leftMargin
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

            property bool _extraButton: !_defaultSet && tileSet && !tileSet.complete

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
                    text: tileSet ? tileSet.name : ""
                    font.pointSize: _saveRealEstate ? ScreenTools.defaultFontPointSize : ScreenTools.mediumFontPointSize
                    horizontalAlignment: Text.AlignHCenter
                    visible: _defaultSet
                }
                QGCTextField {
                    id: editSetName
                    objectName: "offlineMapEditor_infoSetName"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    visible: !_defaultSet
                    text: tileSet ? tileSet.name : ""
                }
                QGCLabel {
                    objectName: "offlineMapEditor_infoMapType"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    wrapMode: Text.WordWrap
                    text: {
                        if (tileSet) {
                            if (tileSet.defaultSet)
                                return qsTr("System Wide Tile Cache")
                            else
                                return "(" + tileSet.mapTypeStr + ")"
                        } else
                            return ""
                    }
                    horizontalAlignment: Text.AlignHCenter
                }
                //-- Tile Sets
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: tileSet && !_defaultSet
                    QGCLabel { text: qsTr("Zoom Levels:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoZoomLevels"; text: tileSet ? (tileSet.minZoom + " - " + tileSet.maxZoom) : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !_defaultSet
                    QGCLabel { text: qsTr("Total:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoTotal"; text: (tileSet ? tileSet.totalTileCountStr : "") + " (" + (tileSet ? tileSet.totalTilesSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: tileSet && !_defaultSet && tileSet.uniqueTileCount > 0
                    QGCLabel { text: qsTr("Unique:"); width: infoView._labelWidth }
                    QGCLabel { text: (tileSet ? tileSet.uniqueTileCountStr : "") + " (" + (tileSet ? tileSet.uniqueTileSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }

                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: tileSet && !_defaultSet && !tileSet.complete
                    QGCLabel { text: qsTr("Downloaded:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoDownloaded"; text: (tileSet ? tileSet.savedTileCountStr : "") + " (" + (tileSet ? tileSet.savedTileSizeStr : "") + ")"; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: tileSet && !_defaultSet && !tileSet.complete && tileSet.errorCount > 0
                    QGCLabel { text: qsTr("Error Count:"); width: infoView._labelWidth }
                    QGCLabel { text: tileSet ? tileSet.errorCountStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                //-- Default Tile Set
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _defaultSet
                    QGCLabel { text: qsTr("Size:"); width: infoView._labelWidth }
                    QGCLabel { objectName: "offlineMapEditor_infoDefaultSize"; text: tileSet ? tileSet.savedTileSizeStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: _defaultSet
                    QGCLabel { text: qsTr("Tile Count:"); width: infoView._labelWidth }
                    QGCLabel { text: tileSet ? tileSet.savedTileCountStr : ""; horizontalAlignment: Text.AlignRight; width: infoView._valueWidth }
                }
                Row {
                    spacing: ScreenTools.defaultFontPixelWidth
                    anchors.horizontalCenter: parent.horizontalCenter
                    QGCButton {
                        objectName: "offlineMapEditor_resumeButton"
                        text: qsTr("Resume Download")
                        visible: tileSet && !_defaultSet && !tileSet.complete && !tileSet.downloading
                        width: ScreenTools.defaultFontPixelWidth * 16
                        onClicked: tileSet.resumeDownloadTask()
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_cancelDownloadButton"
                        text: qsTr("Cancel Download")
                        visible: tileSet && !_defaultSet && !tileSet.complete && tileSet.downloading
                        width: ScreenTools.defaultFontPixelWidth * 16
                        onClicked: tileSet.cancelDownloadTask()
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_deleteButton"
                        text: qsTr("Delete")
                        width: ScreenTools.defaultFontPixelWidth * (infoView._extraButton ? 6 : 10)
                        onClicked: deleteConfirmationDialogFactory.open()
                        enabled: tileSet && tileSet.savedTileSize > 0
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_infoOkButton"
                        text: qsTr("Ok")
                        width: ScreenTools.defaultFontPixelWidth * (infoView._extraButton ? 6 : 10)
                        visible: !_defaultSet
                        enabled: editSetName.text !== ""
                        onClicked: {
                            // The set is gone if a terrain data version change deleted it meanwhile
                            if (tileSet && editSetName.text !== tileSet.name) {
                                QGroundControl.mapEngineManager.renameTileSet(tileSet, editSetName.text)
                            }
                            _map.destroy()
                        }
                    }
                    QGCButton {
                        objectName: "offlineMapEditor_infoCloseButton"
                        text: _defaultSet ? qsTr("Close") : qsTr("Cancel")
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
        visible: _showPreview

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
            border.color: _mapAdjustedColor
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
                onClicked: _showPreview = false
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

            property var sliderMinZoom: sliderMinZoom
            property var sliderMaxZoom: sliderMaxZoom

            Column {
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: _margins
                anchors.left: parent.left
                spacing: _margins

                QGCButton {
                    objectName: "offlineMapEditor_showPreviewsButton"
                    text: qsTr("Show zoom previews")
                    visible: !_showPreview
                    onClicked: _showPreview = !_showPreview
                }

                ZoomPreviewMap {
                    id: minZoomPreview
                    objectName: "offlineMapEditor_minZoomPreview"
                    width: addNewSetView.width / 4
                    height: addNewSetView.height / 4
                    zoomLevel: sliderMinZoom.value
                    label: qsTr("Min Zoom: %1").arg(sliderMinZoom.value)
                }

                ZoomPreviewMap {
                    id: maxZoomPreview
                    objectName: "offlineMapEditor_maxZoomPreview"
                    width: minZoomPreview.width
                    height: minZoomPreview.height
                    zoomLevel: sliderMaxZoom.value
                    label: qsTr("Max Zoom: %1").arg(sliderMaxZoom.value)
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
                    font.pointSize: _saveRealEstate ? ScreenTools.defaultFontPointSize : ScreenTools.mediumFontPointSize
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
                                visible: !_saveRealEstate
                            }
                            QGCComboBox {
                                id: mapCombo
                                objectName: "offlineMapEditor_mapTypeCombo"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                model: QGroundControl.mapEngineManager.mapList
                                onActivated: (index) => {
                                    mapType = textAt(index)
                                }
                                Component.onCompleted: {
                                    var index = mapCombo.find(mapType)
                                    if (index === -1) {
                                        console.warn("Active map name not in combo", mapType)
                                    } else {
                                        mapCombo.currentIndex = index
                                    }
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
                                    handleChanges()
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
                                    font.pointSize: _adjustableFontPointSize
                                    anchors.horizontalCenter: parent.horizontalCenter
                                }

                                Slider {
                                    id: sliderMinZoom
                                    objectName: "offlineMapEditor_minZoomSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: sliderTouchArea * 1.25
                                    from: _minDownloadZoom
                                    to: _maxDownloadZoom
                                    stepSize: 1
                                    live: true
                                    property bool _updateSetting: false
                                    Component.onCompleted: {
                                        sliderMinZoom.value = _settings.minZoomLevelDownload.rawValue
                                        _updateSetting = true
                                    }
                                    onValueChanged: {
                                        if (sliderMinZoom.value > sliderMaxZoom.value) {
                                            sliderMaxZoom.value = sliderMinZoom.value
                                        }
                                        if (_updateSetting) {
                                            // Don't update setting until after Component.onCompleted since bad values come through before that
                                            _settings.minZoomLevelDownload.rawValue = value
                                        }
                                        handleChanges()
                                    }
                                    handle: Rectangle {
                                        x: sliderMinZoom.leftPadding + sliderMinZoom.visualPosition * (sliderMinZoom.availableWidth - width)
                                        y: sliderMinZoom.topPadding + sliderMinZoom.availableHeight * 0.5 - height * 0.5
                                        implicitWidth: sliderTouchArea
                                        implicitHeight: sliderTouchArea
                                        radius: sliderTouchArea * 0.5
                                        color: qgcPal.windowCard
                                        border.width: 1
                                        border.color: qgcPal.textPrimary
                                        Label {
                                            text: sliderMinZoom.value
                                            anchors.centerIn: parent
                                            font.family: ScreenTools.normalFontFamily
                                            font.pointSize: ScreenTools.smallFontPointSize
                                            color: qgcPal.textPrimary
                                        }
                                    }
                                } // Slider - min zoom

                                Slider {
                                    id: sliderMaxZoom
                                    objectName: "offlineMapEditor_maxZoomSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    height: sliderTouchArea * 1.25
                                    from: _minDownloadZoom
                                    to: _maxDownloadZoom
                                    stepSize: 1
                                    live: true
                                    property bool _updateSetting: false
                                    Component.onCompleted: {
                                        sliderMaxZoom.value = _settings.maxZoomLevelDownload.rawValue
                                        _updateSetting = true
                                    }
                                    onValueChanged: {
                                        if (sliderMaxZoom.value < sliderMinZoom.value) {
                                            sliderMinZoom.value = sliderMaxZoom.value
                                        }
                                        if (_updateSetting) {
                                            // Don't update setting until after Component.onCompleted since bad values come through before that
                                            _settings.maxZoomLevelDownload.rawValue = value
                                        }
                                        handleChanges()
                                    }
                                    handle: Rectangle {
                                        x: sliderMaxZoom.leftPadding + sliderMaxZoom.visualPosition * (sliderMaxZoom.availableWidth - width)
                                        y: sliderMaxZoom.topPadding + sliderMaxZoom.availableHeight * 0.5 - height * 0.5
                                        implicitWidth: sliderTouchArea
                                        implicitHeight: sliderTouchArea
                                        radius: sliderTouchArea * 0.5
                                        color: qgcPal.windowCard
                                        border.width: 1
                                        border.color: qgcPal.textPrimary
                                        Label {
                                            text: sliderMaxZoom.value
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
                                        font.pointSize: _adjustableFontPointSize
                                    }
                                    QGCLabel {
                                        objectName: "offlineMapEditor_tileCount"
                                        text: QGroundControl.mapEngineManager.tileCountStr
                                        font.pointSize: _adjustableFontPointSize
                                    }

                                    QGCLabel {
                                        text: qsTr("Est Size:")
                                        font.pointSize: _adjustableFontPointSize
                                    }
                                    QGCLabel {
                                        objectName: "offlineMapEditor_tileSize"
                                        text: QGroundControl.mapEngineManager.tileSizeStr
                                        font.pointSize: _adjustableFontPointSize
                                    }
                                }
                            } // Column - Zoom info
                        } // Rectangle - Zoom info

                        QGCLabel {
                            objectName: "offlineMapEditor_tooManyTiles"
                            text: qsTr("Too many tiles")
                            visible: _tooManyTiles
                            color: qgcPal.errorText
                            anchors.horizontalCenter: parent.horizontalCenter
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
                                enabled: !_tooManyTiles && setName.text.length > 0
                                onClicked: {
                                    if (QGroundControl.mapEngineManager.findName(setName.text)) {
                                        duplicateName.visible = true
                                    } else {
                                        QGroundControl.mapEngineManager.startDownload(setName.text, mapType)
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
        anchors.margins: _margins
        anchors.left: parent.left
        anchors.top: parent.top
        map: _map
        showMission: false
        showAllItems: false
        visible: _addNewSetViewObject
    }

    QGCPopupDialogFactory {
        id: errorDialogFactory

        dialogComponent: errorDialogComponent
    }

    Component {
        id: errorDialogComponent

        QGCSimpleMessageDialog {
            title: qsTr("Error Message")
            text: QGroundControl.mapEngineManager.errorMessage
            buttons: Dialog.Close
        }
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
                if (!tileSet) {
                    return ""
                }
                if (tileSet.defaultSet) {
                    return qsTr("This will delete all tiles INCLUDING the tile sets you have created yourself.\n\nIs this really what you want?")
                }
                return qsTr("Delete %1 and all its tiles.\n\nIs this really what you want?").arg(tileSet.name)
            }
            buttons: Dialog.Yes | Dialog.No

            onAccepted: {
                if (tileSet) {
                    QGroundControl.mapEngineManager.deleteTileSet(tileSet)
                }
                _map.destroy()
            }
        }
    }
}
