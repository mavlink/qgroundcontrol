/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick

import QGroundControl
import QGroundControl.GeoMap

/// Mission-item overlay for the GeoMap: instantiates the GeoMap-native visual
/// declared by each item's VisualMissionItem.geoMapVisualQML (every item
/// type states its own visual, simple items included, rather than
/// special-casing GeoMapWaypointItem outside the dispatch). Items with
/// no GeoMap-native visual render nothing: the home item, already shown via
/// its own GeoMapPin, and any item that declares none.
/// Overlapping waypoint markers are grouped: a
/// click reports the whole group in either mode, and settled top-down 2D also
/// collapses each group into one badged marker.
Item {
    id: root

    property var missionController
    property var scene
    property var surfaceModel
    property real homeTerrainBias: 0   ///< See GeoMapWaypointItem.homeTerrainBias
    property bool interactive: false   ///< The current item can be edited by dragging its markers
    property bool pickable: true       ///< The markers take clicks; false lets them through to the map
    property var mapView               ///< GeoMapView for the polygon tools of the items edited by an area
    /// The area of a pattern turns red when any of it hits the terrain. False where the stretches which do are marked.
    property bool areaShowsTerrainCollision: true

    /// Screen distance within which waypoint markers are grouped: a small marker's radius. 0 while no waypoint
    /// marker is loaded.
    readonly property real groupingDistance: _sizeMarker ? _sizeMarker.smallIndicatorSize / 2 : 0

    // A loaded waypoint marker, for the size of the markers
    property Item _sizeMarker: null

    /// A marker was clicked; item is its VisualMissionItem
    signal itemClicked(var item)

    /// The current item's marker was dragged; coordinate is the horizontal position it was dragged to
    signal itemDragged(var item, var coordinate)

    /// As itemDragged, for a takeoff marker that stands on the launch position (see
    /// GeoMapWaypointItem.atLaunchPosition): the launch position is what the drag moves
    signal launchPositionDragged(var item, var coordinate)

    /// A marker overlapping others was clicked; items are the group's
    /// VisualMissionItems by sequence number, marker the clicked GeoMapWaypointItem
    signal groupClicked(var items, var marker)

    /// Markers moved on screen (zoom, resize, 2D/3D), so an open group picker is stale.
    /// Center moves don't count: vehicle follow recenters on every position update.
    signal groupsInvalidated()

    readonly property var _camera: scene ? scene.camera : null
    // Top-down 2D only pans, rotates and zooms, so groups change only with the zoom
    readonly property bool _collapse: _camera !== null && _camera.mode === GeoMapCamera.Mode2D && _camera.isTopDown
                                      && scene.terrainScale === 0

    // Re-evaluates when a marker moves or the current item changes
    readonly property var _groupingState: {
        const state = []
        const items = root.missionController ? root.missionController.visualItems : null
        for (let i = 0; items && i < items.count; ++i) {
            const item = items.get(i)
            if (item.isSimpleItem && item.specifiesCoordinate) {
                state.push([item.coordinate, item.isCurrentItem])
            } else if (item.isTakeoffItem) {
                // Shown at the launch position, see GeoMapWaypointItem
                state.push([item.launchCoordinate, item.isCurrentItem])
            }
        }
        return state
    }

    function _trackMarkerSize() {
        if (!root._sizeMarker) {
            const markers = root._waypointMarkers()
            root._sizeMarker = markers.length > 0 ? markers[0] : null
        }
    }

    function _waypointMarkers() {
        const markers = []
        for (let i = 0; i < repeater.count; ++i) {
            const loader = repeater.itemAt(i)
            if (loader && loader.item && loader.item.hasOwnProperty("collapsed")) {
                markers.push(loader.item)
            }
        }
        return markers
    }

    // Groups of on-screen waypoint markers, each led by its representative: the
    // current item, else the lowest sequence number
    function _markerGroups() {
        const markers = root._waypointMarkers().filter(marker => marker.hasMarker && marker.projected)
        markers.sort((first, second) => {
            const firstCurrent = first.item.isCurrentItem || first.item.hasCurrentChildItem
            const secondCurrent = second.item.isCurrentItem || second.item.hasCurrentChildItem
            if (firstCurrent !== secondCurrent) {
                return firstCurrent ? -1 : 1
            }
            return first.item.sequenceNumber - second.item.sequenceNumber
        })
        if (markers.length === 0) {
            return []
        }
        const points = markers.map(marker => marker.mapToItem(root, marker.anchorPoint.x, marker.anchorPoint.y))
        const representatives = MapMarkerGrouping.representatives(points, markers[0].smallIndicatorSize / 2)
        const groups = []
        const groupsByRepresentative = {}
        for (let i = 0; i < markers.length; ++i) {
            const representative = representatives[i]
            if (!groupsByRepresentative[representative]) {
                groupsByRepresentative[representative] = []
                groups.push(groupsByRepresentative[representative])
            }
            groupsByRepresentative[representative].push(markers[i])
        }
        return groups
    }

    function _regroup() {
        const markers = root._waypointMarkers()
        for (const marker of markers) {
            marker.collapsed = false
            marker.grouped = false
        }
        if (!root._collapse) {
            return
        }
        for (const group of root._markerGroups()) {
            if (group.length > 1) {
                group[0].grouped = true
                for (let i = 1; i < group.length; ++i) {
                    group[i].collapsed = true
                }
            }
        }
    }

    function _scheduleRegroup() {
        Qt.callLater(root._regroup)
    }

    function _markerClicked(marker) {
        const group = root._markerGroups().find(members => members.includes(marker))
        if (group && group.length > 1) {
            const items = group.map(member => member.item)
            items.sort((first, second) => first.sequenceNumber - second.sequenceNumber)
            root.groupClicked(items, marker)
        } else {
            root.itemClicked(marker.item)
        }
    }

    on_CollapseChanged: {
        _scheduleRegroup()
        groupsInvalidated()
    }
    on_GroupingStateChanged: _scheduleRegroup()
    // The tracked marker was unloaded: another one stands in
    on_SizeMarkerChanged: _trackMarkerSize()

    Connections {
        target: root._camera

        function onDistanceChanged() { root.groupsInvalidated() }
        function onViewportSizeChanged() { root.groupsInvalidated() }
    }

    Connections {
        target: root._collapse ? root._camera : null

        function onDistanceChanged() { root._scheduleRegroup() }
        function onCenterElevationChanged() { root._scheduleRegroup() }
        function onViewportSizeChanged() { root._scheduleRegroup() }
    }

    Repeater {
        id: repeater

        model: root.missionController ? root.missionController.visualItems : 0

        Loader {
            asynchronous: true
            active: object.geoMapVisualQML !== ""

            // A mission reload can retire this delegate while its visual is still loading.
            Component.onDestruction: {
                if (status === Loader.Loading) {
                    active = false
                }
            }

            Component.onCompleted: {
                if (active) {
                    setSource(object.geoMapVisualQML, {
                        item: object,
                        scene: root.scene,
                        surfaceModel: root.surfaceModel
                    })
                }
            }

            onLoaded: {
                // Declared by GeoMapWaypointItem and the landing pattern
                // visuals; wire it up without hardcoding filenames here
                if (item.hasOwnProperty("homeTerrainBias")) {
                    item.homeTerrainBias = Qt.binding(() => root.homeTerrainBias)
                }
                const visual = item
                if (visual.pickable !== undefined) {
                    visual.pickable = Qt.binding(() => root.pickable)
                }
                if (visual.node3DOpacity !== undefined) {
                    // The 3D node does not follow this container's opacity
                    visual.node3DOpacity = Qt.binding(() => root.opacity)
                }
                if (visual.draggable !== undefined) {
                    visual.draggable = Qt.binding(() => root.interactive && object.isCurrentItem
                                                    && !(object.homePositionFromVehicle && object.launchTakeoffAtSameLocation))
                }
                if (visual.hasOwnProperty("mapView")) {
                    visual.mapView = Qt.binding(() => root.mapView)
                }
                if (visual.hasOwnProperty("areaShowsTerrainCollision")) {
                    visual.areaShowsTerrainCollision = Qt.binding(() => root.areaShowsTerrainCollision)
                }
                if (visual.hasOwnProperty("collapsed")) {
                    root._trackMarkerSize()
                    visual.clicked.connect(() => root._markerClicked(visual))
                    visual.dragged.connect((coordinate) => {
                        if (visual.atLaunchPosition) {
                            root.launchPositionDragged(object, coordinate)
                        } else {
                            root.itemDragged(object, coordinate)
                        }
                    })
                    root._scheduleRegroup()
                } else if (visual.clicked !== undefined) {
                    visual.clicked.connect(() => root.itemClicked(object))
                }
            }
        }
    }
}
