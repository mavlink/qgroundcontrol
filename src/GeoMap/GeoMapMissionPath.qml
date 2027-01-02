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

/// Mission path for the GeoMap: a 3D ribbon connecting the mission items in
/// sequence order (simple items at their coordinate; complex items at their
/// generic entryCoordinate/exitCoordinate, with nothing drawn between the two:
/// what is flown inside a complex item is drawn by its own visual), at true
/// (AMSL) altitude. A leg is flown in its destination item's frame (ArduPilot
/// AC_WPNav): legs arriving at a terrain-frame item are draped over the DEM
/// with a linear AGL ramp, legs arriving at a NAV_SPLINE_WAYPOINT follow the
/// segment's 3D spline samples, all other legs are straight lines. Legs
/// that pass below the terrain draw in collisionColor. With a terrainProfile
/// only the parts of a leg which do draw in it, and show through the terrain,
/// and those under the minimum clearance draw in lowColor. Stays visible
/// in 2D mode (crossfade3D off), same as GeoMapFlightPath. Rebuilt wholesale
/// on any mission change (missions are edited, not streamed, so the flight
/// path's incremental append API is not needed here).
GeoMapItem {
    id: root

    enum Leg { Generic, Terrain, Takeoff, Land, Interior, Return }

    property var missionController
    property var vehicle       ///< Active vehicle, for the RTL-to-home segment
    property var plannedHomePosition: QtPositioning.coordinate()  ///< Return endpoint of a plan being edited, preferred over the vehicle's home
    // DEM-vs-home-AMSL bias (see GeoMapVehicleItem), computed once by the
    // consumer for the active vehicle and shared with GeoMapMissionItems
    // instead of being re-sampled here independently
    property real homeTerrainBias: 0
    property real lineWidth: ScreenTools.defaultFontPixelHeight / 5
    property color lineColor: QGroundControl.globalPalette.mapMissionTrajectory
    property color collisionColor: QGroundControl.globalPalette.mapTerrainClearanceHit
    property color lowColor: lineColor
    /// TerrainProfile of a plan being edited: what it found is drawn instead of a check against the drawn terrain
    property var terrainProfile: null

    altitudeMode: GeoMapItem.Absolute
    crossfade3D: false
    node3DOpacity: opacity
    coordinate: {
        if (!_geometry || !_geometry.anchorCoordinate.isValid) {
            return QtPositioning.coordinate()
        }
        const anchor = _geometry.anchorCoordinate
        return QtPositioning.coordinate(anchor.latitude, anchor.longitude, anchor.altitude + root.homeTerrainBias)
    }
    visible: !!missionController

    // The geometry lives inside the 3D delegate (created/destroyed with the
    // scene); this bridges its anchor out for the coordinate binding above
    property var _geometry: null

    readonly property var _camera: scene ? scene.camera : null

    // Pixel-to-scene-unit factor at unit distance; the shader scales it by
    // each vertex's own camera distance
    readonly property real _screenFactor: _camera ? _camera.unitsPerPixelAtUnitDistance : 0

    // terrainHeightAt does not notify: bumped as terrain tiles arrive while a route point waits on its terrain query
    property int _terrainRev: 0

    // Last interior drawn for each spline leg ({to, interior}), keyed by the leg's origin item
    property var _splineInteriors: new Map()

    // amsl of a route point, NaN for a survey in the terrain frame: it is drawn over the terrain data (see
    // GeoMapTransectStyleVisuals), so the path must meet it there
    function _routeAmsl(visualItem, amsl) {
        return root._isTerrainFrameSurvey(visualItem) ? NaN : amsl
    }

    function _isTerrainFrameSurvey(visualItem) {
        return !visualItem.isSimpleItem && !visualItem.entranceAlt && !!visualItem.cameraCalc
               && visualItem.cameraCalc.distanceMode === QGroundControl.AltitudeFrameTerrain
    }

    // Altitude to draw a route point at; amsl is NaN while an item waits on its terrain query, and for a survey in the
    // terrain frame (see _routeAmsl). A structure scan is entered at its entrance altitude: the distance of its camera
    // to the surface is the one it keeps from the structure.
    function _displayAmsl(visualItem, coordinate, amsl) {
        root._terrainRev
        let aglAltitude = NaN
        let terrainHeight = NaN
        if (visualItem.isSimpleItem) {
            aglAltitude = visualItem.altitude.rawValue
            if (isNaN(amsl) && root.surfaceModel) {
                terrainHeight = root.surfaceModel.terrainHeightAt(coordinate)
            }
        } else {
            if (visualItem.entranceAlt) {
                aglAltitude = visualItem.entranceAlt.rawValue
            } else if (visualItem.cameraCalc) {
                aglAltitude = visualItem.cameraCalc.distanceToSurface.rawValue
            }
            if (isNaN(amsl) && root.surfaceModel) {
                terrainHeight = root.surfaceModel.terrainDataHeightAt(coordinate)
            }
        }
        return GeoMapAltitude.displayAmsl(amsl, aglAltitude, terrainHeight, root.homeTerrainBias)
    }

    // Ordered route points ({coordinate, leg}) of every item the vehicle
    // actually routes through, mirroring MissionController::_recalcFlightPathSegments:
    // items must specifiesCoordinate && !isStandaloneCoordinate to get a
    // segment (excludes RTL, which has no mission-encoded coordinate, and
    // standalone items like ROI); a qualifying item contributes its
    // entryCoordinate, plus its exitCoordinate too when that differs
    // (exitCoordinateSameAsEntry false) — for a simple item these are always
    // the same point, for a complex item the ribbon ends at its entry and
    // starts again at its exit. Hitting RTL stops the walk and
    // links the last point to home instead (linkEndToHome); a multirotor gets
    // a level point over home first, then descends. A land item ends
    // the walk at its entry: its interior path (loiter exit -> touchdown) is
    // drawn by the landing pattern visual from the slope start, not straight
    // from the loiter center, and _recalcFlightPathSegments draws no segment
    // after a landing item either. The walk starts at item 1 (item 0 is the
    // MissionSettingsItem, i.e. home); home is prepended only when the mission
    // starts from the ground — rover, or a takeoff command before the first
    // coordinate item — mirroring linkStartToHome. A takeoff without a
    // coordinate adds the top of its vertical climb over home. leg is the type of the leg
    // ARRIVING at a point, mirroring segmentTypeForPair: Takeoff / Land
    // destinations first, then Terrain for a terrain-frame destination
    // (MAV_FRAME_GLOBAL_TERRAIN_ALT), else Generic; Interior is a complex
    // item's own entry -> exit span, which has no flight path segment; Return is
    // the way back to home after an RTL. item is
    // the visual item the point belongs to, used to look up the spline of the
    // leg leaving it. Recomputes automatically on any
    // structural or per-item change since the loop below reads every
    // NOTIFY-backed property it depends on.
    readonly property var _routePoints: {
        const points = []
        if (root.missionController) {
            const items = root.missionController.visualItems
            let linkStartToHome = root.vehicle ? root.vehicle.rover : false
            let startTakeoff = null
            for (let i = 1; i < items.count; ++i) {
                const visualItem = items.get(i)
                if (visualItem.isSimpleItem && visualItem.command === MAVLinkEnums.MAV_CMD_NAV_RETURN_TO_LAUNCH) {
                    const returnCoordinate = root.plannedHomePosition.isValid ? root.plannedHomePosition
                                           : (root.vehicle ? root.vehicle.homePosition : QtPositioning.coordinate())
                    if (points.length > 0 && returnCoordinate.isValid) {
                        // A multirotor RTL flies home level and descends over it; RTL_ALT is not accounted for (#15495)
                        const descend = !!root.vehicle && root.vehicle.multiRotor
                        if (descend) {
                            points.push({
                                coordinate: QtPositioning.coordinate(returnCoordinate.latitude, returnCoordinate.longitude,
                                                                     points[points.length - 1].coordinate.altitude),
                                leg: GeoMapMissionPath.Return,
                                item: null
                            })
                        }
                        points.push({ coordinate: returnCoordinate,
                                      leg: GeoMapMissionPath.Return,
                                      item: null })
                    }
                    break
                }
                if (points.length === 0 && visualItem.isTakeoffItem) {
                    linkStartToHome = true
                    startTakeoff = visualItem
                }
                if (visualItem.specifiesCoordinate && !visualItem.isStandaloneCoordinate) {
                    const entryAmsl = root._routeAmsl(visualItem, visualItem.amslEntryAlt)
                    points.push({
                        coordinate: QtPositioning.coordinate(visualItem.entryCoordinate.latitude,
                                                             visualItem.entryCoordinate.longitude,
                                                             root._displayAmsl(visualItem, visualItem.entryCoordinate, entryAmsl)),
                        pendingAmsl: isNaN(entryAmsl),
                        pendingOnTerrainData: isNaN(entryAmsl) && !visualItem.isSimpleItem,
                        leg: visualItem.isTakeoffItem ? GeoMapMissionPath.Takeoff
                             : visualItem.isLandCommand ? GeoMapMissionPath.Land
                             : (visualItem.isSimpleItem ? visualItem.altitudeFrame === QGroundControl.AltitudeFrameTerrain
                                                        : root._isTerrainFrameSurvey(visualItem)) ? GeoMapMissionPath.Terrain
                             : GeoMapMissionPath.Generic,
                        item: visualItem
                    })
                    if (visualItem.isLandCommand) {
                        break
                    }
                    if (!visualItem.exitCoordinateSameAsEntry) {
                        const exitAmsl = root._routeAmsl(visualItem, visualItem.amslExitAlt)
                        points.push({
                            coordinate: QtPositioning.coordinate(visualItem.exitCoordinate.latitude,
                                                                 visualItem.exitCoordinate.longitude,
                                                                 root._displayAmsl(visualItem, visualItem.exitCoordinate, exitAmsl)),
                            pendingAmsl: isNaN(exitAmsl),
                            pendingOnTerrainData: isNaN(exitAmsl) && !visualItem.isSimpleItem,
                            leg: GeoMapMissionPath.Interior,
                            item: visualItem
                        })
                    }
                }
            }
            if (linkStartToHome && points.length > 0 && items.count > 0) {
                const home = items.get(0)
                if (home.coordinate.isValid) {
                    // A takeoff without a coordinate (ArduPilot) has no route point, so add its vertical climb over
                    // home; the leg leaving home then starts from the top of it (MissionController::climbFromHome)
                    const climb = !!startTakeoff && !startTakeoff.specifiesCoordinate
                                  && !(root.vehicle && root.vehicle.fixedWing)
                    const start = [{
                        coordinate: QtPositioning.coordinate(home.coordinate.latitude,
                                                             home.coordinate.longitude,
                                                             root._displayAmsl(home, home.coordinate, home.amslEntryAlt)),
                        pendingAmsl: isNaN(home.amslEntryAlt),
                        pendingOnTerrainData: isNaN(home.amslEntryAlt) && !home.isSimpleItem,
                        leg: GeoMapMissionPath.Generic,
                        item: climb ? null : home
                    }]
                    if (climb) {
                        start.push({
                            coordinate: QtPositioning.coordinate(home.coordinate.latitude,
                                                                 home.coordinate.longitude,
                                                                 root._displayAmsl(startTakeoff, home.coordinate,
                                                                                   startTakeoff.amslExitAlt)),
                            pendingAmsl: isNaN(startTakeoff.amslExitAlt),
                            leg: GeoMapMissionPath.Takeoff,
                            item: home
                        })
                    }
                    points.unshift(...start)
                }
            }
        }
        return points
    }

    // Straight legs longer than this are subdivided along the great circle:
    // the geometry joins points linearly in
    // Web Mercator, which diverges materially from the actual route over long
    // distances
    readonly property real _maxSegmentLengthM: 50000

    // Terrain-frame legs sample the DEM at this spacing (same idea as
    // FenceWallGeometry), capped so a degenerate long leg can't explode the
    // vertex count
    readonly property real _terrainSampleSpacingM: 50
    readonly property int _maxTerrainSamplesPerLeg: 200

    // Terrain sampling can't live in the _routePoints binding: terrainHeightAt
    // is not NOTIFY-reactive, so draping is re-run explicitly here on route
    // changes and on terrainHeightsChanged as DEM patches stream in.
    // Returns the ribbon points and a highlight per point. An invalid
    // coordinate breaks the ribbon (see FlightPathGeometry.setPath).
    function _expandedPath() {
        const points = root._routePoints
        const coordinates = []
        const highlights = []
        for (let i = 0; i < points.length; ++i) {
            const coord = points[i].coordinate
            if (i > 0 && points[i].leg === GeoMapMissionPath.Interior) {
                // No segment is flown from a complex item's entry to its exit: the ribbon starts again at the exit
                coordinates.push(QtPositioning.coordinate(), coord)
                highlights.push(0, 0)
            } else if (i > 0) {
                const prev = points[i - 1].coordinate
                const legPoints = [prev]
                const spline = root._splineLegInterior(points, i)
                if (spline.length > 0) {
                    legPoints.push(...spline)
                } else if (points[i].leg === GeoMapMissionPath.Terrain && root.surfaceModel) {
                    root._appendTerrainLeg(legPoints, prev, coord)
                } else {
                    legPoints.push(...root._longLegSubdivision(prev, coord))
                }
                legPoints.push(coord)
                for (const piece of root._coloredPieces(legPoints, root._legStretches(points, i))) {
                    // Start a piece of another color at a copy of the point before it, so that the color changes there
                    // instead of blending along the leg
                    const recolored = piece.level !== highlights[highlights.length - 1]
                    for (const point of recolored ? piece.points : piece.points.slice(1)) {
                        coordinates.push(point)
                        highlights.push(piece.level)
                    }
                }
            } else {
                coordinates.push(coord)
                highlights.push(0)
            }
        }
        return { coordinates: coordinates, highlights: highlights }
    }

    // What to mark on the leg arriving at points[i], see GeoMapAltitude.coloredPieces
    function _legStretches(points, i) {
        if (root.terrainProfile) {
            return points[i - 1].item ? root.terrainProfile.legStretches(points[i - 1].item) : []
        }
        return root._legCollisions[i] ? [{ begin: 0, end: 1, hit: true }] : []
    }

    function _coloredPieces(legPoints, stretches) {
        return GeoMapAltitude.coloredPieces(
                    legPoints, stretches, (from, to) => from.distanceTo(to),
                    (from, to, fraction) => {
                        const point = from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to))
                        return QtPositioning.coordinate(point.latitude, point.longitude,
                                                        from.altitude + ((to.altitude - from.altitude) * fraction))
                    })
    }

    // Interior points of the leg arriving at points[i] when it is flown as a
    // spline (none otherwise): the segment's samples between the endpoints,
    // at their AMSL altitude. A sample's altitude is unknown while an endpoint
    // waits on its terrain query, so it is ramped between the endpoints then,
    // like a straight leg. A terrain-frame spline is flown relative to the
    // terrain (ArduPilot AC_WPNav terrain_alt), so its samples are draped over
    // the DEM with the same AGL ramp as a straight terrain leg, plus the
    // curve's own vertical shape. The samples are recomputed after an edit
    // moves the route's endpoints, so until they join them again the leg
    // keeps its last drawn curve rather than flashing straight on each drag step.
    function _splineLegInterior(points, i) {
        const result = []
        if (points[i].leg === GeoMapMissionPath.Interior || !root.missionController || !points[i - 1].item) {
            return result
        }
        const samples = root.missionController.splinePathFrom(points[i - 1].item)
        if (samples.length < 3) {
            return result
        }
        const prev = points[i - 1].coordinate
        const coord = points[i].coordinate
        const first = samples[0]
        const last = samples[samples.length - 1]
        if (first.latitude !== prev.latitude || first.longitude !== prev.longitude
                || last.latitude !== coord.latitude || last.longitude !== coord.longitude) {
            const drawn = root._splineInteriors.get(points[i - 1].item)
            return drawn && drawn.to === points[i].item ? drawn.interior : result
        }
        const drape = points[i].leg === GeoMapMissionPath.Terrain && !!root.surfaceModel
        const prevTerrain = drape ? root.surfaceModel.terrainHeightAt(prev) : 0
        const destTerrain = drape ? root.surfaceModel.terrainHeightAt(coord) : 0
        for (let j = 1; j < samples.length - 1; ++j) {
            const sample = samples[j]
            const fraction = j / (samples.length - 1)
            let altitude
            if (drape) {
                altitude = GeoMapAltitude.drapedSplineAltitude(samples, j, prev.altitude, coord.altitude, prevTerrain,
                                                               destTerrain, root.surfaceModel.terrainHeightAt(sample))
            } else if (isNaN(sample.altitude)) {
                altitude = prev.altitude + ((coord.altitude - prev.altitude) * fraction)
            } else {
                altitude = sample.altitude
            }
            result.push(QtPositioning.coordinate(sample.latitude, sample.longitude, altitude))
        }
        root._splineInteriors.set(points[i - 1].item, { to: points[i].item, interior: result })
        return result
    }

    // Interior points of a straight leg (none when it is short enough)
    function _longLegSubdivision(prev, coord) {
        const result = []
        const distance = prev.distanceTo(coord)
        if (distance <= root._maxSegmentLengthM) {
            return result
        }
        const segments = Math.ceil(distance / root._maxSegmentLengthM)
        const azimuth = prev.azimuthTo(coord)
        for (let j = 1; j < segments; ++j) {
            const point = prev.atDistanceAndAzimuth((j * distance) / segments, azimuth)
            result.push(QtPositioning.coordinate(point.latitude, point.longitude,
                                                 prev.altitude + ((coord.altitude - prev.altitude) * j) / segments))
        }
        return result
    }

    // ArduPilot flies a terrain-frame leg at a height above terrain that
    // ramps from the origin's AGL to the destination's while riding the
    // terrain profile (AC_WPNav terrain offset); approximate that by draping
    // the leg over the DEM with a linear AGL ramp. AGLs are computed against
    // the same DEM the surface renders from, so the ribbon meets both
    // endpoint markers exactly (the DEM-vs-home AMSL bias cancels between
    // the endpoint and sample terms).
    function _appendTerrainLeg(result, prev, coord) {
        const distance = prev.distanceTo(coord)
        const steps = Math.min(Math.ceil(distance / root._terrainSampleSpacingM), root._maxTerrainSamplesPerLeg)
        if (steps < 2) {
            return
        }
        const azimuth = prev.azimuthTo(coord)
        const prevAgl = prev.altitude - root.surfaceModel.terrainHeightAt(prev)
        const destAgl = coord.altitude - root.surfaceModel.terrainHeightAt(coord)
        for (let j = 1; j < steps; ++j) {
            const s = j / steps
            const point = prev.atDistanceAndAzimuth(distance * s, azimuth)
            result.push(QtPositioning.coordinate(point.latitude, point.longitude,
                                                 root.surfaceModel.terrainHeightAt(point) + prevAgl + ((destAgl - prevAgl) * s)))
        }
    }

    // Per route point: the leg arriving there passes below the terrain
    // (the rules of TerrainProfile, which checks a plan being edited). The vehicle
    // chooses its way back to home, so that isn't checked. A straight terrain-frame leg
    // rides the terrain and never collides; a terrain-frame spline does where
    // its own vertical shape takes it below the terrain.
    property var _legCollisions: []

    function _computeLegCollisions() {
        const points = root._routePoints
        const collisions = points.map(() => false)
        // The legs of a rover or a submarine aren't a flight path
        if (root.terrainProfile || !root.surfaceModel || (root.vehicle && (root.vehicle.rover || root.vehicle.sub))) {
            return collisions
        }
        const straightUpTakeoff = !(root.vehicle && root.vehicle.fixedWing)
        for (let i = 1; i < points.length; ++i) {
            const leg = points[i].leg
            if (leg === GeoMapMissionPath.Interior || leg === GeoMapMissionPath.Return) {
                continue
            }
            if (leg === GeoMapMissionPath.Terrain) {
                // The draped samples carry the leg's clearance over the terrain under each of them
                collisions[i] = root._splineLegInterior(points, i).some(
                            sample => root._demFrame(sample).altitude < root.surfaceModel.terrainHeightAt(sample))
                continue
            }
            const coord = points[i].coordinate
            let prev = points[i - 1].coordinate
            // MissionController::_createFlightPathSegmentWorker: a non-fixed-wing
            // climbs vertically, then flies over at the takeoff altitude
            if (leg === GeoMapMissionPath.Takeoff && straightUpTakeoff) {
                prev = QtPositioning.coordinate(prev.latitude, prev.longitude, coord.altitude)
            }
            // With a takeoff which has no coordinate (ArduPilot) a fixed wing climbs from the ground on the leg leaving home
            const fromGround = leg === GeoMapMissionPath.Takeoff || (!straightUpTakeoff && points[i - 1].item === root.missionController.visualItems.get(0))
            // A landing pattern is arrived at in the air
            const toGround = leg === GeoMapMissionPath.Land && points[i].item.isSimpleItem
            // Check the same pieces _expandedPath draws
            const spline = root._splineLegInterior(points, i)
            const chain = [prev, ...(spline.length > 0 ? spline : root._longLegSubdivision(prev, coord)), coord]
            for (let j = 1; j < chain.length && !collisions[i]; ++j) {
                collisions[i] = root.surfaceModel.segmentBelowTerrain(
                            root._demFrame(chain[j - 1]), root._demFrame(chain[j]),
                            fromGround && j === 1,
                            toGround && j === chain.length - 1)
            }
        }
        return collisions
    }

    // Route altitudes are vehicle AMSL; the rendered DEM sits homeTerrainBias above that frame
    function _demFrame(coord) {
        return QtPositioning.coordinate(coord.latitude, coord.longitude, coord.altitude + root.homeTerrainBias)
    }

    function _setGeometryPath() {
        const path = root._expandedPath()
        _geometry.setPath(path.coordinates, path.highlights)
    }

    function _reloadPath() {
        if (_geometry) {
            const routeItems = new Set(root._routePoints.map(point => point.item))
            for (const item of Array.from(root._splineInteriors.keys())) {
                if (!routeItems.has(item)) {
                    root._splineInteriors.delete(item)
                }
            }
            root._legCollisions = root._computeLegCollisions()
            root._setGeometryPath()
        }
    }

    function _refreshCollisions() {
        if (!_geometry) {
            return
        }
        const collisions = root._computeLegCollisions()
        const changed = collisions.some((collision, i) => collision !== root._legCollisions[i])
        root._legCollisions = collisions
        if (changed) {
            root._setGeometryPath()
        }
    }

    function _redrapePath() {
        if (_geometry) {
            root._setGeometryPath()
        }
    }

    // Qt.callLater coalesces rebuild bursts (per-patch terrainHeightsChanged
    // during tile streaming, route + terrain changes in one pass) into one
    // re-drape, same idea as FenceWallGeometry::_scheduleRebuild
    function _scheduleReloadPath() {
        Qt.callLater(root._reloadPath)
    }

    function _scheduleCollisionRefresh() {
        Qt.callLater(root._refreshCollisions)
    }

    on_RoutePointsChanged: _scheduleReloadPath()
    onHomeTerrainBiasChanged: _scheduleCollisionRefresh()

    // Spline samples are recomputed after the route's own properties change,
    // and also on edits the route does not observe (a waypoint's hold time)
    Connections {
        target: root.missionController

        function onSplinePathsChanged() { root._scheduleReloadPath() }
    }

    onTerrainProfileChanged: _scheduleReloadPath()

    Connections {
        target: root.terrainProfile

        function onProfileChanged() {
            Qt.callLater(root._redrapePath)
        }
    }

    readonly property bool _hasTerrainLeg: _routePoints.some(p => p.leg === GeoMapMissionPath.Terrain)
    // A route point with an unknown altitude stands on the terrain, see _displayAmsl: a simple item on the drawn
    // surface, which changes with the view, and any other on the terrain data. A survey that follows the terrain
    // never gets an altitude, so it must not have the route worked out again whenever the view changes.
    readonly property bool _hasPendingOnSurface: _routePoints.some(p => p.pendingAmsl && !p.pendingOnTerrainData)
    readonly property bool _hasPendingOnTerrainData: _routePoints.some(p => p.pendingOnTerrainData)

    Connections {
        target: root.surfaceModel

        // Draped legs follow the drawn mesh, which also changes on patch churn
        function onTerrainHeightsChanged() {
            if (root._hasPendingOnSurface) {
                root._terrainRev++
            }
            if (root._hasTerrainLeg) {
                Qt.callLater(root._redrapePath)
            }
        }

        function onTerrainDataChanged() {
            if (root._hasPendingOnTerrainData) {
                root._terrainRev++
            }
            root._scheduleCollisionRefresh()
        }
    }

    delegate3D: Component {
        // z offsets are relative altitudes; flatten them with the terrain
        // during the 2D<->3D transition (anchor z already tracks terrainScale
        // through GeoMapItem)
        Node {
            scale: Qt.vector3d(1, 1, root.scene ? root.scene.terrainScale : 1)

            Model {
                geometry: FlightPathGeometry {
                    id: pathGeometry

                    scene: root.scene
                }

                materials: CustomMaterial {
                    shadingMode: CustomMaterial.Unshaded
                    cullMode: Material.NoCulling
                    // Opaque unless the path is dimmed: blending would move it to the transparent pass
                    sourceBlend: root.node3DOpacity < 1 ? CustomMaterial.SrcAlpha : CustomMaterial.NoBlend
                    destinationBlend: root.node3DOpacity < 1 ? CustomMaterial.OneMinusSrcAlpha : CustomMaterial.NoBlend
                    vertexShader: "shaders/flightpath.vert"
                    fragmentShader: "shaders/flightpath.frag"

                    property real lineWidth: root.lineWidth
                    property real innerWidth: 0
                    property real screenFactor: root._screenFactor
                    property color pathColor: root.lineColor
                    property color highlightColor: root.collisionColor
                    property color secondHighlightColor: root.lowColor
                    // A part below the terrain would not be seen otherwise
                    property real highlightPull: root.terrainProfile ? 0.5 : 0
                    property real pathOpacity: root.node3DOpacity
                    // Ramps in as the terrain flattens, effectively disabling
                    // depth testing in 2D mode (see flightpath.vert)
                    property real depthPull: root.scene ? 0.5 * (1.0 - root.scene.terrainScale) : 0.0
                }

                Component.onCompleted: {
                    root._geometry = pathGeometry
                    root._reloadPath()
                }
                Component.onDestruction: root._geometry = null
            }
        }
    }
}
