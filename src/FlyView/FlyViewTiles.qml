pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls
import QGroundControl.VideoManager

/// The strip of tiles in the bottom left corner of the Fly View, which places it by that corner: the map and every video
/// source, but the one that has the main view. A tap on a tile gives it the main view. The strip scrolls where the tiles
/// don't fit, can be hidden and resized, and a tile can be detached to a window of its own.
Item {
    id: root

    /// The width the strip may take.
    property real maximumWidth: 0
    /// Height of the view the strip is in, half of which the tiles may take.
    property real viewHeight: 0
    /// Width of the view the strip is in.
    property real viewWidth: 0
    property VideoManager videoManager: QGroundControl.videoManager
    /// How long, in milliseconds, the streams in tiles stay connected once the strip is hidden.
    property int hiddenGrace: root.videoManager.idleSourceGraceMs

    /// The map has the main view, as it always has without video.
    readonly property bool mapIsMain: !root.videoManager.hasVideo || root._mapChosen
    /// What the map is to be in while it hasn't the main view: its tile, or its own window.
    readonly property Item mapTarget: root.mapIsMain ? null : (mapWindow.detached ? mapWindow.contentItem : mapSlot)
    readonly property real tileHeight: {
        const wanted = root._tileLines > 0
                     ? root._tileLines * ScreenTools.defaultFontPixelHeight
                     : Math.min(ScreenTools.defaultFontPixelHeight * 8, root.viewWidth * 0.2 / root._tileAspectRatio)
        return Math.round(Math.max(root._minimumTileLines * ScreenTools.defaultFontPixelHeight, Math.min(wanted, root.viewHeight / 2)))
    }
    readonly property real tileWidth: Math.round(root.tileHeight * root._tileAspectRatio)

    readonly property string _mapIsMainSettingsKey: "MainFlyWindowIsMap"
    readonly property string _expandedSettingsKey:  "IsPIPVisible"
    readonly property string _tileLinesSettingsKey: "FlyViewTileHeightLines"
    readonly property real _tileAspectRatio:    16 / 9
    readonly property real _minimumTileLines:   4
    readonly property real _iconSize:           Math.min(ScreenTools.defaultFontPixelHeight * 2.5, root.tileHeight / 2)
    readonly property bool _showIcons:          root._expanded && (ScreenTools.isMobile || stripHover.hovered || resizeArea.pressed)
    readonly property bool _mapInStrip:         !root.mapIsMain && !mapWindow.detached
    readonly property int _tileCount: {
        let count = root._mapInStrip ? 1 : 0
        const sources = root.videoManager.sources
        for (let i = 0; i < sources.length; i++) {
            if (root._isInStrip(sources[i])) {
                count++
            }
        }
        return count
    }
    readonly property real _tilesWidth: root._tileCount * (root.tileWidth + tilesRow.spacing) - tilesRow.spacing

    property bool _mapChosen:   QGroundControl.loadBoolGlobalSetting(root._mapIsMainSettingsKey, true)
    property bool _expanded:    QGroundControl.loadBoolGlobalSetting(root._expandedSettingsKey, true)
    /// Height of the tiles in lines of text, as the user set it; 0 for the default.
    property real _tileLines:   Number(QGroundControl.loadGlobalSetting(root._tileLinesSettingsKey, "0")) || 0
    /// The windows of the video sources that are detached.
    property var _videoWindows: []

    function showMap() {
        root._setMapChosen(true)
    }

    /// Gives @p source, one that has a tile, the main view.
    function showVideo(source) {
        root.videoManager.selectSource(source)
        root._setMapChosen(false)
    }

    function setExpanded(expanded) {
        root._expanded = expanded
        QGroundControl.saveBoolGlobalSetting(root._expandedSettingsKey, expanded)
    }

    function _setMapChosen(chosen) {
        root._mapChosen = chosen
        QGroundControl.saveBoolGlobalSetting(root._mapIsMainSettingsKey, chosen)
    }

    /// Whether @p source has a tile, in the strip or detached.
    function _hasTile(source) {
        return root.videoManager.hasVideo && (source.tile || (root.mapIsMain && source === root.videoManager.mainSource))
    }

    function _isInStrip(source) {
        return root._hasTile(source) && !root._videoWindows.some(videoWindow => videoWindow.source === source)
    }

    function _detachMap() {
        // Not bound: the user resizes the window
        mapWindow.width = root.tileWidth * 2
        mapWindow.height = root.tileHeight * 2
        mapWindow.detached = true
    }

    function _detachVideo(source) {
        const videoWindow = videoWindowComponent.createObject(root, { source: source, width: root.tileWidth * 2, height: root.tileHeight * 2 })
        root._videoWindows = root._videoWindows.concat([videoWindow])
        videoWindow.show()
    }

    function _attachVideo(videoWindow) {
        if (root._videoWindows.includes(videoWindow)) {
            root._videoWindows = root._videoWindows.filter(other => other !== videoWindow)
            videoWindow.destroy()
        }
    }

    width:      root._expanded ? Math.max(0, Math.min(root._tilesWidth, root.maximumWidth)) : showButton.width
    height:     root._expanded ? root.tileHeight : showButton.height
    // Full screen shows the main view alone
    visible:    root.videoManager.hasVideo && root._tileCount > 0 && !root.videoManager.fullScreen

    onMapIsMainChanged: {
        if (root.mapIsMain) {
            mapWindow.detached = false
            // The user had the video in full screen, not the map which takes its place
            root.videoManager.fullScreen = false
        }
    }

    component StripIcon: Image {
        id: stripIcon

        property alias mouseArea: iconMouseArea

        signal clicked()

        width:              root._iconSize
        height:             width
        sourceSize.height:  height
        fillMode:           Image.PreserveAspectFit

        MouseArea {
            id:             iconMouseArea
            anchors.fill:   parent
            onClicked:      stripIcon.clicked()
        }
    }

    component DetachButton: StripIcon {
        property bool hovered: false

        objectName: "flyViewTileDetachButton"
        source:     "/qmlimages/PiP.svg"
        visible:    !ScreenTools.isMobile && hovered
    }

    // The tiles' streams play while the strip shows them, or a window of one does. In full screen they stay connected, for
    // recordings and to be back at once, but aren't decoded.
    Binding {
        id:             shownBinding
        target:         root.videoManager
        property:       "tilesShown"
        value:          true
        when:           root._expanded || root._videoWindows.length > 0
        restoreMode:    Binding.RestoreNone
    }

    // Hidden for longer, the strip lets go of them: nothing is fetched for tiles nobody sees.
    Timer {
        interval:       root.hiddenGrace
        running:        !shownBinding.when
        onTriggered:    root.videoManager.tilesShown = false
    }

    HoverHandler { id: stripHover }

    // A mouse wheel turns one way only, which the strip doesn't scroll.
    WheelHandler {
        acceptedDevices:    PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => {
            const wanted = flickable.contentX - event.angleDelta.y
            flickable.contentX = Math.max(0, Math.min(wanted, flickable.contentWidth - flickable.width))
        }
    }

    QGCFlickable {
        id:                 flickable
        objectName:         "flyViewTilesFlickable"
        anchors.fill:       parent
        contentWidth:       root._tilesWidth
        contentHeight:      height
        flickableDirection: Flickable.HorizontalFlick
        interactive:        contentWidth > width
        visible:            root._expanded

        Row {
            id:         tilesRow
            spacing:    ScreenTools.defaultFontPixelWidth

            Rectangle {
                id: mapTile

                objectName:     "flyViewMapTile"
                width:          root.tileWidth
                height:         root.tileHeight
                color:          qgcPal.mapWidgetBorderDark
                border.color:   qgcPal.mapWidgetBorderLight
                border.width:   1
                clip:           true
                visible:        root._mapInStrip

                Item {
                    id:                 mapSlot
                    anchors.fill:       parent
                    anchors.margins:    mapTile.border.width
                }

                TileNameLabel { text: qsTr("Map") }

                MouseArea {
                    anchors.fill:       parent
                    onClicked:          root.showMap()
                    onDoubleClicked:    {} // The second click of a double-click on the tile that was here
                }

                HoverHandler { id: mapHover }

                DetachButton {
                    hovered:    mapHover.hovered
                    onClicked:  root._detachMap()
                }
            }

            Repeater {
                model: root.videoManager.sources

                Loader {
                    id: tileLoader

                    required property VideoStreamController modelData

                    readonly property bool _inView: tileLoader.x + tileLoader.width > flickable.contentX
                                                    && tileLoader.x < flickable.contentX + flickable.width

                    active:     root._isInStrip(tileLoader.modelData)
                    // The loader of a source that has no tile would still take a place in the row.
                    visible:    tileLoader.active

                    sourceComponent: VideoTile {
                        objectName: "flyViewVideoTile"
                        source:         tileLoader.modelData
                        videoManager:   root.videoManager
                        // The main picture plays on out of view: photos are taken of it, and a tap on the tile shows it
                        // at once.
                        shown:          (root._expanded && !root.videoManager.fullScreen && tileLoader._inView) || tileLoader.modelData === root.videoManager.mainSource
                        width:          root.tileWidth
                        height:         root.tileHeight
                        onClicked:      root.showVideo(tileLoader.modelData)

                        HoverHandler { id: videoHover }

                        DetachButton {
                            hovered:    videoHover.hovered
                            onClicked:  root._detachVideo(tileLoader.modelData)
                        }
                    }
                }
            }
        }
    }

    StripIcon {
        objectName:     "flyViewTilesHideButton"
        anchors.left:   parent.left
        anchors.bottom: parent.bottom
        source:         "/qmlimages/pipHide.svg"
        visible:        root._showIcons
        onClicked:      root.setExpanded(false)
    }

    StripIcon {
        objectName:                 "flyViewTilesResizeHandle"
        anchors.right:              parent.right
        anchors.top:                parent.top
        source:                     "/qmlimages/pipResize.svg"
        visible:                    root._showIcons
        mouseArea.enabled:          false
    }

    // Takes drags also while its icon doesn't show
    MouseArea {
        id:                 resizeArea
        width:              root._iconSize
        height:             width
        anchors.right:      parent.right
        anchors.top:        parent.top
        cursorShape:        Qt.SizeBDiagCursor
        preventStealing:    true
        visible:            root._expanded

        property point _start
        property real _startHeight: 0

        onPressed: (mouse) => {
            resizeArea._start = resizeArea.mapToItem(root.parent, mouse.x, mouse.y)
            resizeArea._startHeight = root.tileHeight
        }
        onPositionChanged: (mouse) => {
            // The area moves with the strip's top right corner, the view doesn't
            const position = resizeArea.mapToItem(root.parent, mouse.x, mouse.y)
            const lines = (resizeArea._startHeight + resizeArea._start.y - position.y) / ScreenTools.defaultFontPixelHeight
            root._tileLines = Math.max(root._minimumTileLines, Math.min(lines, root.viewHeight / 2 / ScreenTools.defaultFontPixelHeight))
        }
        onReleased: QGroundControl.saveGlobalSetting(root._tileLinesSettingsKey, String(root._tileLines))
    }

    Rectangle {
        id:         showButton
        objectName: "flyViewTilesShowButton"
        width:      ScreenTools.defaultFontPixelHeight * 2
        height:     width
        radius:     ScreenTools.defaultFontPixelHeight / 3
        color:      Qt.rgba(0, 0, 0, 0.75)
        visible:    !root._expanded

        Image {
            width:              parent.width * 0.75
            height:             width
            sourceSize.height:  height
            anchors.centerIn:   parent
            source:             "/res/buttonRight.svg"
            fillMode:           Image.PreserveAspectFit
        }

        MouseArea {
            anchors.fill:   parent
            onClicked:      root.setExpanded(true)
        }
    }

    Window {
        id: mapWindow

        property bool detached: false

        title:      qsTr("Map")
        color:      qgcPal.window
        visible:    mapWindow.detached
        onClosing:  mapWindow.detached = false
    }

    Component {
        id: videoWindowComponent

        Window {
            id: videoWindow

            required property VideoStreamController source

            readonly property bool _hasTile: !!videoWindow.source && Array.from(root.videoManager.sources).includes(videoWindow.source)
                                             && root._hasTile(videoWindow.source)

            function _attachIfWithoutTile() {
                if (!videoWindow._hasTile) {
                    root._attachVideo(videoWindow)
                }
            }

            objectName: "flyViewVideoWindow"
            title:      videoWindow.source ? videoWindow.source.displayName : ""
            color:      "black"

            // Not at once: a source that changes places with another one has no tile on the way
            on_HasTileChanged:  Qt.callLater(videoWindow._attachIfWithoutTile)
            onClosing:          root._attachVideo(videoWindow)

            Loader {
                anchors.fill:   parent
                active:         videoWindow._hasTile

                sourceComponent: VideoTile {
                    source:         videoWindow.source
                    videoManager:   root.videoManager
                }
            }
        }
    }

    QGCPalette { id: qgcPal }
}
