/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtQuick3D
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

import "GeoMapAltitude.js" as GeoMapAltitude

/// Simple-mission waypoint marker for the GeoMap: a colored dot that
/// crossfades into a 3D sphere, with an always-visible label: the sequence
/// number, or the first letter of the item's abbreviation when it has one.
/// Marker color matches the existing 2D FlyView convention (MissionItemIndexLabel):
/// current item highlighted, everything else a plain indicator color.
/// Renders nothing for complex mission items, the home item, or items with
/// no real coordinate (e.g. RTL, which flies to home dynamically rather than
/// a mission-encoded lat/lon) — see visible. A takeoff without a coordinate
/// of its own (ArduCopter climbs over the launch position) stands there.
/// A loiter item of a vehicle that circles it also shows the circle, with a
/// radius handle and clickable direction arrows while draggable.
GeoMapItem {
    id: root

    property var item          ///< VisualMissionItem for this marker
    // DEM-vs-home-AMSL bias (see GeoMapVehicleItem), computed once by the
    // consumer for the active vehicle and shared across every marker instead
    // of each one re-sampling the same DEM lookup independently
    property real homeTerrainBias: 0
    property real size: ScreenTools.defaultFontPixelHeight * 1.5
    property bool collapsed: false  ///< Drawn by another marker of its overlap group (see GeoMapMissionItems)
    property bool grouped: false    ///< Stands for an overlap group: shows a "…" badge
    property bool draggable: false  ///< Dragging the marker or its loiter radius edits the item, not the map view
    property bool pickable: true    ///< The marker takes clicks and drags; false lets them through to the map

    readonly property bool atLaunchPosition: item ? item.isTakeoffItem && !item.specifiesCoordinate : false
    readonly property bool hasMarker: !!item && item.isSimpleItem
                                      && (item.specifiesCoordinate || (atLaunchPosition && _position.isValid))
    readonly property real smallIndicatorSize: size * 0.75

    readonly property var _position: !item ? QtPositioning.coordinate()
                                           : (atLaunchPosition ? item.launchCoordinate : item.coordinate)

    // terrainHeightAt does not notify, so _terrainRev re-evaluates the fallback as terrain tiles arrive.
    property int _terrainRev: 0
    readonly property real _pendingTerrainHeight: {
        root._terrainRev
        return item && isNaN(item.amslEntryAlt) && surfaceModel ? surfaceModel.terrainHeightAt(root._position) : NaN
    }
    // item.amslEntryAlt is AMSL per QGC's own terrain-query pipeline, which
    // can disagree with GeoMap's own DEM tiles; bias-corrected the same way
    // GeoMapVehicleItem aligns the vehicle marker to the rendered mesh.
    // It is NaN while a terrain-frame item waits on its terrain query.
    readonly property real _amsl: !item ? NaN : GeoMapAltitude.displayAmsl(
        item.amslEntryAlt,
        item.isSimpleItem ? item.altitude.rawValue : NaN,
        _pendingTerrainHeight,
        homeTerrainBias)

    // Terrain-relative items stand at their height above the terrain, so moving one changes its height
    readonly property bool _terrainRelative: !!item && item.isSimpleItem
        && (item.altitudeFrame === QGroundControl.AltitudeFrameTerrain
            || item.altitudeFrame === QGroundControl.AltitudeFrameCalcAboveTerrain)

    // The current item (or a complex item with a current child) is highlighted
    readonly property bool _isCurrentItem: item ? (item.isCurrentItem || item.hasCurrentChildItem) : false

    // Matches MissionItemIndexLabel.qml's existing convention: current item
    // is "green", everything else is the plain map indicator color
    readonly property color _markerColor: root._isCurrentItem ? "green" : qgcPal.mapIndicator

    // MissionItemIndexLabel also grows the indicator for the current item
    // (small: !checked) and for a group; mirrored here for both the 2D dot and 3D sphere
    readonly property real _indicatorSize: (root._isCurrentItem || root.grouped) ? root.size : root.smallIndicatorSize

    readonly property var _camera: scene ? scene.camera : null

    // Constant apparent size, same technique as GeoMapVehicleItem: scene
    // units per screen pixel at the marker's view depth. Built-in
    // QtQuick3D meshes are 100 units across.
    readonly property real _modelScale: _camera
        ? root._indicatorSize * (root.viewDepth > 0 ? root.viewDepth : _camera.distance) * _camera.unitsPerPixelAtUnitDistance / 100
        : 1

    signal clicked()
    signal dragged(var coordinate)  ///< Horizontal position the marker was dragged to

    function _coordinateUnderCursor(target) {
        const heightAt = root._terrainRelative && root.surfaceModel
            ? (coordinate) => root.surfaceModel.terrainHeightAt(coordinate) + root.item.altitude.rawValue
            : null
        return GeoMapAltitude.coordinateUnderCursor(root.scene.camera, target, root.scenePosition.z,
                                                    root.scene.verticalScale * root.scene.terrainScale, heightAt)
    }

    objectName: "geoMapWaypointMarker"
    width: size
    height: size
    anchorPoint: Qt.point(width / 2, height / 2)
    altitudeMode: GeoMapItem.Absolute
    coordinate: item ? QtPositioning.coordinate(_position.latitude, _position.longitude, _amsl + homeTerrainBias)
                     : QtPositioning.coordinate()
    visible: hasMarker && !collapsed

    delegate3D: Component {
        Node {
            Node {
                scale: Qt.vector3d(root._modelScale, root._modelScale, root._modelScale)

                Model {
                    source: "#Sphere"

                    materials: PrincipledMaterial {
                        baseColor: root._markerColor
                    }
                }
            }

            GeoMapDropLine {
                dropLength: dropShadow.dropLength
                lineScale: dropShadow.dropLineScale
                lineColor: root._markerColor
            }
        }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    Loader {
        // Next to the marker instead of in it: the circle stays while another marker of an overlap group draws this one
        parent: root.parent
        z: -1
        active: root.hasMarker && !!root.item.showLoiterRadius
        sourceComponent: loiterCircleComponent
    }

    Component {
        id: loiterCircleComponent

        GeoMapLoiterCircle {
            objectName: "geoMapWaypointLoiterCircle"
            scene: root.scene
            surfaceModel: root.surfaceModel
            center: root.coordinate
            // The item holds the direction as the sign of its radius
            radius: isNaN(root.item.loiterRadius) ? 0 : Math.abs(root.item.loiterRadius)
            clockwise: !(root.item.loiterRadius < 0)
            interactive: root.draggable
            borderColor: root.item.terrainCollision ? QGroundControl.globalPalette.mapTerrainClearanceHit : QGroundControl.globalPalette.mapMissionTrajectory

            onRadiusEdited: (radius) => root.item.loiterRadius = clockwise ? radius : -radius
            onClockwiseEdited: (clockwise) => root.item.loiterRadius = clockwise ? radius : -radius
        }
    }

    // Which way the gimbal points here in the mission: a quarter circle around its yaw, behind the marker. It stays
    // in screen space in 3D too, where the direction is exact for a top-down camera and approximate under tilt.
    Canvas {
        readonly property real _radius: ScreenTools.defaultFontPixelHeight
        // The gimbal yaw is relative to the vehicle's
        readonly property real _bearing: root.item ? root.item.missionVehicleYaw + root.item.missionGimbalYaw : NaN

        objectName: "geoMapWaypointGimbalYaw"
        anchors.centerIn: parent
        width: _radius * 2
        height: width
        // Camera heading rotates map north on screen; the indicator follows
        rotation: isNaN(_bearing) ? 0 : _bearing + (root._camera ? root._camera.heading : 0)
        opacity: 0.75
        visible: !root.grouped && !isNaN(_bearing)

        onPaint: {
            const context = getContext("2d")
            context.clearRect(0, 0, width, height)
            context.beginPath()
            context.moveTo(_radius, _radius)
            // 45 degrees to either side of straight up, which the rotation turns to the bearing
            context.arc(_radius, _radius, _radius, -0.75 * Math.PI, -0.25 * Math.PI)
            context.closePath()
            context.fillStyle = "white"
            context.fill()
        }
        on_RadiusChanged: requestPaint()
    }

    Rectangle {
        anchors.centerIn: parent
        width: root._indicatorSize
        height: root._indicatorSize
        radius: width / 2
        color: root._markerColor
        opacity: root.contentOpacity2D
    }

    // Extra circle to indicate selection
    Rectangle {
        anchors.centerIn: parent
        width: root._indicatorSize * 1.4
        height: width
        radius: width / 2
        color: "transparent"
        border.color: Qt.rgba(1, 1, 1, 0.5)
        border.width: 1
        opacity: root.contentOpacity2D
        visible: root._isCurrentItem
    }

    QGCLabel {
        objectName: "geoMapWaypointMarkerLabel"
        anchors.centerIn: parent
        // The first letter of an abbreviation ("T" for takeoff) replaces the number
        text: {
            if (!root.item) {
                return ""
            }
            return root.item.abbreviation !== "" ? root.item.abbreviation.charAt(0) : root.item.sequenceNumber
        }
        color: "white"
        font.bold: true
    }

    QGCLabel {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        text: "…"
        color: "white"
        font.pointSize: ScreenTools.smallFontPointSize
        visible: root.grouped
    }

    // The item itself tracks the projected marker position at any tilt, so
    // this hit target follows the 3D sphere through the 2D<->3D crossfade
    GeoMapMarkerMouseArea {
        anchors.fill: parent
        marker: root
        enabled: root.pickable
        draggable: root.draggable

        onMarkerClicked: root.clicked()
        onDragged: (target) => {
            // The marker sits on the horizontal plane at its height, so it stays under the cursor at any tilt
            const coordinate = root._coordinateUnderCursor(target)
            if (coordinate.isValid) {
                root.dragged(coordinate)
            }
        }
    }

    GeoMapDropShadow {
        id: dropShadow
        geoItem: root
        indicatorSize: root._indicatorSize
    }

    Connections {
        target: root.surfaceModel
        enabled: !!root.item && isNaN(root.item.amslEntryAlt)

        function onTerrainHeightsChanged() {
            root._terrainRev++
        }
    }
}
