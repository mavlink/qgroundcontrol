/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtPositioning
import QtQuick.Shapes

import QGroundControl
import QGroundControl.GeoMap

/// Base visual shared by Fixed Wing and VTOL landing patterns on GeoMap:
/// GeoMap-native port of the common elements in
/// src/PlanView/FWLandingPatternMapVisual.qml / VTOLLandingPatternMapVisual.qml
/// (flight path, loiter circle, final-approach/landing markers). The markers
/// are clickable to change the current item and, while draggable, move the
/// pattern; the loiter circle then edits its radius and direction, which the
/// QtLocation visuals do not. Placing the landing point by a map click is
/// not ported.
Item {
    id: root

    property var item          ///< VisualMissionItem (LandingComplexItem)
    property var scene
    property var surfaceModel
    // DEM-vs-home-AMSL bias, wired by GeoMapMissionItems (see GeoMapWaypointItem)
    property real homeTerrainBias: 0
    property string landingLabel: ""   ///< Label for the landing-point marker (VTOL overrides to "Land")
    property real node3DOpacity: 1     ///< Dimming of the markers' 3D nodes, see GeoMapItem.node3DOpacity
    property bool pickable: true       ///< The markers take clicks and drags; false lets them through to the map
    property bool draggable: false     ///< The pattern is edited by its markers and loiter circle, not the map panned

    signal clicked()

    readonly property bool _useLoiterToAlt: item.useLoiterToAlt.rawValue
    // Approach leg descends from the final-approach altitude to the landing
    // altitude; project at those AMSL heights so the 3D view shows the slope
    // instead of a ground-hugging line
    readonly property real _approachAltAMSL: item.amslEntryAlt + homeTerrainBias
    readonly property real _landAltAMSL: item.amslExitAlt + homeTerrainBias
    readonly property var _flightPath: {
        const from = _useLoiterToAlt ? item.slopeStartCoordinate : item.finalApproachCoordinate
        return [QtPositioning.coordinate(from.latitude, from.longitude, _approachAltAMSL),
                QtPositioning.coordinate(item.landingCoordinate.latitude, item.landingCoordinate.longitude, _landAltAMSL)]
    }

    GeoMapProjectedPath {
        id: flightPathProjector
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinates: root._flightPath
    }

    // Flight path (final approach/loiter exit -> landing point)
    Shape {
        visible: root.item.landingCoordSet && flightPathProjector.projected
        ShapePath {
            strokeColor: QGroundControl.globalPalette.mapMissionTrajectory
            strokeWidth: 2
            fillColor: "transparent"
            PathPolyline { path: flightPathProjector.screenPoints }
        }
    }

    // Loiter circle: the radius and direction are edited on it while the markers are draggable
    GeoMapLoiterCircle {
        objectName: "geoMapLandingLoiterCircle"
        scene: root.scene
        surfaceModel: root.surfaceModel
        center: QtPositioning.coordinate(root.item.finalApproachCoordinate.latitude,
                                         root.item.finalApproachCoordinate.longitude,
                                         root._approachAltAMSL)
        radius: root.item.loiterRadius.rawValue
        clockwise: root.item.loiterClockwise.rawValue
        // A radius change keeps the point the glide slope starts at, and moves the loiter point
        fixedPoint: root.item.slopeStartCoordinate
        interactive: root.draggable
        borderColor: "green"
        borderWidth: 2
        visible: root._useLoiterToAlt && root.item.landingCoordSet

        onRadiusEdited: (radius) => root.item.loiterRadius.rawValue = radius
        onClockwiseEdited: (clockwise) => root.item.loiterClockwise.rawValue = clockwise
    }

    // Final approach / loiter point
    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: QtPositioning.coordinate(root.item.finalApproachCoordinate.latitude,
                                             root.item.finalApproachCoordinate.longitude,
                                             root._approachAltAMSL)
        index: root.item.sequenceNumber
        label: root._useLoiterToAlt ? qsTr("Loiter") : qsTr("Approach")
        checked: root.item.isCurrentItem
        node3DOpacity: root.node3DOpacity
        visible: root.item.landingCoordSet
        pickable: root.pickable
        draggable: root.draggable

        onClicked: root.clicked()
        // Only turns about the landing point: the distance from it is set in the editor
        onDragged: (coordinate) => root.item.turnFinalApproachTowards(coordinate)
    }

    // Landing point
    GeoMapMissionLabel {
        scene: root.scene
        surfaceModel: root.surfaceModel
        altitudeMode: GeoMapItem.Absolute
        coordinate: QtPositioning.coordinate(root.item.landingCoordinate.latitude,
                                             root.item.landingCoordinate.longitude,
                                             root._landAltAMSL)
        index: root.item.lastSequenceNumber
        label: root.landingLabel
        checked: root.item.isCurrentItem
        node3DOpacity: root.node3DOpacity
        visible: root.item.landingCoordSet
        pickable: root.pickable
        draggable: root.draggable

        onClicked: root.clicked()
        // The whole pattern follows, keeping its heading and distances
        onDragged: (coordinate) => {
            root.item.coordinate = QtPositioning.coordinate(coordinate.latitude, coordinate.longitude)
        }
    }
}
