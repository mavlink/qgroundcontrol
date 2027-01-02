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
import QtQuick3D.Helpers
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// 2D/3D map control. Renders the LOD surface patch quadtree with full
/// Google Earth-style camera gestures (pan, orbit, zoom, twist, first-person
/// look) and no view chrome.
Item {
    id: root

    // Keep map item overlays (GeoMapItem) inside the viewport
    clip: true

    property alias camera: geoCamera

    // Block pinch-to-zoom while virtual joystick thumbs are down (issue #13450)
    property bool pinchZoomDisabledByVirtualJoysticks: false

    /// Imagery draped on the surface, as "Provider Type" (see QGCMapUrlEngine);
    /// defaults to the shared map setting. Empty disables imagery.
    property string mapType: QGroundControl.settingsManager.flightMapSettings.mapProvider.rawValue
                             + " " + QGroundControl.settingsManager.flightMapSettings.mapType.rawValue

    /// false: flat ground with no elevation fetches, for a plain 2D map
    property bool terrain: true

    /// false: gestures cannot rotate or tilt the camera (orbit, look, two-finger
    /// twist), leaving a north-up pan/zoom-only map. Programmatic pose changes
    /// still apply.
    property bool rotationGesturesEnabled: true

    // Plain left-click/tap (no drag, no modifier)
    // in viewport coordinates; consumers convert via surfaceCoordinateAt
    signal mapClicked(var position)

    // Geographic coordinate of the rendered terrain surface under a screen
    // point (viewport pixels): the pick lands on the visible front surface,
    // so ridges occlude the ground behind them. Works at any tilt, unlike a
    // ground-plane pick which can land kilometers past elevated terrain.
    // Invalid coordinate on a sky pick.
    function surfaceCoordinateAt(screenPos) {
        return patchModel.surfaceCoordinateAtScreenPoint(geoCamera, screenPos,
                                                         geoScene.verticalScale * geoScene.terrainScale)
    }

    // Auto-centering: one-shot GCS/vehicle centering
    // plus vehicle following, all decided by the shared MapPositionTracker
    property alias allowGCSLocationCenter: _positionTracker.allowGCSLocationCenter
    property alias allowVehicleLocationCenter: _positionTracker.allowVehicleLocationCenter
    property alias keepVehicleCentered: _positionTracker.keepVehicleCentered
    property alias positionTracker: _positionTracker
    readonly property real _vehicleFollowCameraClearance: 10
    property rect followViewportRect: Qt.rect(0, 0, width, height)   ///< Map area the followed vehicle is kept within
    property var followOccluders: []                                ///< Rects within the viewport covered by host UI
    property bool followOffscreenVehicle: true                      ///< false: the map is not recentered when the vehicle leaves the viewport
    property bool showGCSLocation: true                             ///< false: the ground station marker is not shown

    // Live SurfaceModel stats for debug overlays
    property alias patchCount: patchModel.patchCount
    property alias pendingCount: patchModel.pendingCount
    property alias maxZoomLevel: patchModel.maxZoomLevel
    property alias modelStats: patchModel.statsText
    property alias perfCapturing: patchModel.capturing

    function startPerfCapture() {
        patchModel.startCapture()
    }

    // Returns the CSV file path (empty on failure)
    function stopPerfCapture() {
        return patchModel.stopCapture()
    }

    readonly property int cameraAnimationMs: 500

    readonly property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    readonly property var _activeVehicleCoordinate: _activeVehicle ? _activeVehicle.coordinate : QtPositioning.coordinate()
    // Vehicle items render at coordinate.altitude + home terrain bias (see
    // GeoMapVehicleItem): occluder-follow must track that same rendered point or
    // the recenter target is vertically off by the bias under a tilted camera
    readonly property var _trackedVehicleCoordinate: _vehicleCoordinateWithHomeTerrainBias(_activeVehicleCoordinate)

    // DEM height minus vehicle-reported AMSL, sampled at home (same math as
    // GeoMapVehicleItem). terrainHeightAt is not a binding dependency, so
    // re-sampled explicitly below as terrain tiles arrive and when home moves.
    property real _homeTerrainBias: 0
    on_HomeTerrainBiasChanged: _positionTracker.centerVehicleIfFollowing()

    // True while the current press belongs to the map: nothing above the map took it, or a control called
    // claimPressForGestures(). Only then may the map gestures take a drag over, so a drag on a control above the map
    // never pans it. Reset when the gesture ends, never during it, or a takeover in progress fails.
    // Limitation: it is one flag for all fingers, so a finger on the map also lets the gestures take a finger on a
    // control (the Fly View turns pinch off while a virtual joystick is held for this reason).
    property bool _pressReachedFloor: false
    readonly property int _gestureGrabPermissions: (_pressReachedFloor ? PointerHandler.CanTakeOverFromItems : 0)
                                                   | PointerHandler.CanTakeOverFromHandlersOfDifferentType
                                                   | PointerHandler.ApprovesTakeOverByAnything

    /// Call from a control's press handler to let a drag that starts on it pan the map
    function claimPressForGestures() {
        _pressReachedFloor = true
    }

    function _gestureGrabChanged(point) {
        if (point.state === EventPoint.Released) {
            _pressReachedFloor = false
        }
    }

    function _updateHomeTerrainBias() {
        if (_activeVehicle && _activeVehicle.homePosition.isValid && !isNaN(_activeVehicle.homePosition.altitude)) {
            _homeTerrainBias = patchModel.terrainDataHeightAt(_activeVehicle.homePosition) - _activeVehicle.homePosition.altitude
        } else {
            _homeTerrainBias = 0
        }
    }

    function _vehicleCoordinateWithHomeTerrainBias(coordinate) {
        return QtPositioning.coordinate(coordinate.latitude, coordinate.longitude, coordinate.altitude + _homeTerrainBias)
    }

    on_ActiveVehicleChanged: _updateHomeTerrainBias()

    // Render-statistics overlay (FPS, frame timing, draw calls, texture/mesh
    // memory) for perf work; owned here because it needs the internal View3D
    property bool renderStats: false

    // Terrain displacement factor (see GeoScene.terrainScale)
    property alias terrainScale: geoScene.terrainScale

    // Scene wiring for map items (GeoMapItem consumers)
    readonly property GeoScene scene: geoScene
    readonly property SurfacePatchModel surfaceModel: patchModel

    function analyzeSurface() {
        patchModel.analyzeSurface()
    }

    // Compass reset: animate heading back to north
    function animateHeadingToNorth() {
        headingAnimation.stop()
        // Wrap through 360 for the short way home; the setter normalizes the
        // final value back to 0
        headingAnimation.to = (geoCamera.heading > 180) ? 360 : 0
        headingAnimation.start()
    }

    // Show the whole QGeoRectangle at the current heading/tilt
    function fitToRegion(region) {
        completeCameraAnimations()
        geoCamera.fitToRegion(region)
    }

    // LOD checker colors for debug mode (imagery off)
    function _lodColor(centerX, centerY, span, zoomLevel) {
        const parity = (Math.round(centerX / span) + Math.round(centerY / span)) & 1
        return Qt.hsla((zoomLevel * 0.13) % 1.0, 0.5, parity ? 0.45 : 0.6, 1.0)
    }

    // Gestures jump a running mode transition to its end state rather
    // than stranding the pose mid-transition (2D mode locks tilt, so a
    // half-finished 3D->2D tilt could never recover by gesture)
    function completeCameraAnimations() {
        tiltAnimation.complete()
        headingAnimation.complete()
        terrainAnimation.complete()
        // A recenter jumped to its end would fight the starting gesture; drop it
        recenterAnimation.stop()
    }

    // Where each mode settles: 2D is top-down over flat terrain, 3D tilted over displaced terrain
    function _defaultTiltForMode(mode) {
        return (mode === GeoMapCamera.Mode3D) ? geoCamera.default3DTilt : 0
    }

    function _terrainScaleForMode(mode) {
        return (mode === GeoMapCamera.Mode3D) ? 1 : 0
    }

    // Applies a saved mode, heading and tilt at once. The mode transition would
    // replace the saved tilt with the mode's default, so it is cut short here
    function restoreCameraView(mode, heading, tilt) {
        const to3D = mode === GeoMapCamera.Mode3D
        geoCamera.mode = to3D ? GeoMapCamera.Mode3D : GeoMapCamera.Mode2D
        tiltAnimation.stop()
        headingAnimation.stop()
        terrainAnimation.stop()
        geoCamera.heading = heading
        geoCamera.tilt = to3D ? tilt : _defaultTiltForMode(geoCamera.mode)
        geoScene.terrainScale = _terrainScaleForMode(geoCamera.mode)
    }

    // Keep the camera's look-at point riding the terrain data, not the drawn
    // mesh: the pivot feeds LOD selection, so following patch churn would loop.
    // Without this the orbit center stays at z=0 and a close-zoom 2D->3D switch
    // over high terrain puts the camera under the mesh (blank view)
    function _updateCenterElevation() {
        geoCamera.centerElevation = patchModel.terrainDataHeightAt(geoCamera.center)
                                    * geoScene.verticalScale * geoScene.terrainScale
    }

    // Scene-space z of the rendered surface under a screen point, so gestures
    // anchor to the terrain the user actually clicked instead of the z=0
    // plane far beneath it. Sample at the ground-plane hit, then refine once
    // at that elevation (same two-step solve as _centerForCoordinateAt).
    function _surfaceZAt(screenPos) {
        const coord = geoCamera.coordinateAtScreenPoint(screenPos)
        if (!coord.isValid) {
            return 0
        }
        const zScale = geoScene.verticalScale * geoScene.terrainScale
        const z = patchModel.terrainHeightAt(coord) * zScale
        const refined = geoCamera.coordinateAtScreenPoint(screenPos, z)
        return refined.isValid ? (patchModel.terrainHeightAt(refined) * zScale) : z
    }

    // Camera center that puts a coordinate, at its altitude, at screenPoint. The solve
    // assumes the camera pivot elevation stays put, but the pivot rides the terrain
    // (_updateCenterElevation): re-solve at the elevation the pivot will settle to
    function _centerForCoordinateAt(coordinate, screenPoint) {
        const target = geoScene.centerForCoordinateAtScreenPoint(coordinate, screenPoint)
        return geoScene.centerForCoordinateAtScreenPoint(coordinate, screenPoint, patchModel.terrainDataHeightAt(target))
    }

    // Centers the vehicle where it is drawn, not the ground under it, which a tilted
    // camera shows elsewhere. The pivot settles to the terrain under the solved center,
    // so the solve is repeated until the two agree within a fraction of a pixel, judged at
    // the zoom cap: there the vehicle is closest to the eye, where even centimeters of
    // mismatch show, and a later zoom-in can bring it there without a new solve.
    // Secant steps converge where plain re-solving oscillates (steep slope under a steep
    // tilt); the passes are bounded and the closest candidate is kept. The follow zoom
    // cap is checked against every pivot the passes reach, or lower terrain there would
    // drop the eye below the vehicle. A vehicle still not below the eye cannot lie on
    // the view's center ray, so its ground point is centered instead
    function _centerForVehicle(vehicleCoordinate) {
        const maxPasses = 8
        const pixelTolerance = 0.25
        const rendered = _vehicleCoordinateWithHomeTerrainBias(vehicleCoordinate)
        const screenCenter = Qt.point(width / 2, height / 2)
        const zScale = geoScene.verticalScale * geoScene.terrainScale
        const renderedZ = rendered.altitude * zScale
        const tiltRadians = geoCamera.tilt * Math.PI / 180
        const solveAt = (pivotElevation) => {
            _enforceVehicleFollowZoomLimit(vehicleCoordinate, pivotElevation * zScale)
            const center = geoScene.centerForCoordinateAtScreenPoint(rendered, screenCenter, pivotElevation)
            return { center: center, pivotElevation: pivotElevation, mismatch: patchModel.terrainDataHeightAt(center) - pivotElevation }
        }
        // Moving the pivot by the mismatch moves the camera rigidly, shifting the vehicle on
        // screen inversely to its depth, which the cap keeps at least the clearance
        const pixelError = (candidate) => {
            return Math.abs(candidate.mismatch * zScale * Math.sin(tiltRadians)) / (_vehicleFollowCameraClearance * geoCamera.unitsPerPixelAtUnitDistance)
        }
        _enforceVehicleFollowZoomLimit(vehicleCoordinate)
        let previous = solveAt(patchModel.terrainDataHeightAt(geoScene.centerForCoordinateAtScreenPoint(rendered, screenCenter)))
        let best = previous
        let current = previous
        for (let pass = 1; (pass < maxPasses) && !(pixelError(best) < pixelTolerance); ++pass) {
            const mismatchChange = current.mismatch - previous.mismatch
            const pivotChange = current.pivotElevation - previous.pivotElevation
            const nextPivot = ((pivotChange !== 0) && (mismatchChange !== 0))
                ? current.pivotElevation - (current.mismatch * pivotChange / mismatchChange)
                : current.pivotElevation + current.mismatch
            previous = current
            current = solveAt(nextPivot)
            if (Math.abs(current.mismatch) < Math.abs(best.mismatch)) {
                best = current
            }
        }
        const eyeZ = (best.pivotElevation * zScale) + (geoCamera.distance * Math.cos(tiltRadians))
        if (!(renderedZ < eyeZ)) {
            return vehicleCoordinate
        }
        return best.center
    }

    function _enforceVehicleFollowZoomLimit(vehicleCoordinate = _activeVehicleCoordinate, pivotElevation = geoCamera.centerElevation) {
        if (!_positionTracker.shouldFollowVehicle() || geoCamera.mode !== GeoMapCamera.Mode3D
                || !vehicleCoordinate.isValid || isNaN(vehicleCoordinate.altitude) || geoScene.terrainScale <= 0) {
            return
        }
        const rendered = _vehicleCoordinateWithHomeTerrainBias(vehicleCoordinate)
        const lowestPivot = Math.min(geoCamera.centerElevation, pivotElevation)
        const verticalGap = (rendered.altitude * geoScene.verticalScale * geoScene.terrainScale) - lowestPivot
        const cosTilt = Math.cos(geoCamera.tilt * Math.PI / 180)
        if (!(verticalGap > 0) || cosTilt <= 0) {
            return
        }
        // The clearance must also cover the near plane, which recedes as the camera backs away
        const minimumDistance = ((verticalGap / cosTilt) + _vehicleFollowCameraClearance) / (1 - geoCamera.nearPlaneFraction)
        if (geoCamera.distance < minimumDistance) {
            geoCamera.distance = minimumDistance
        }
    }

    GeoMapCamera {
        id: geoCamera
        objectName: "geoMapCamera"
        viewportSize: Qt.size(root.width, root.height)
        sceneOrigin: geoScene.sceneOrigin
        // Startup pose: overhead view of a land area with terrain relief so
        // imagery and elevation are visually verifiable (home-position
        // integration comes later). Until this center applies, the camera is
        // unpositioned and SurfaceModel builds nothing (see
        // GeoMapCamera::isPositioned), so the null-island default pose never
        // triggers doomed terrain fetches at (0,0).
        center: QtPositioning.coordinate(47.6329078, -122.0876875)
    }

    GeoScene {
        id: geoScene
        objectName: "geoMapScene"
        camera: geoCamera
        content3D: mapContent3D
    }

    SurfacePatchModel {
        id: patchModel
        objectName: "geoMapPatchModel"
        scene: geoScene
        terrain: root.terrain
        statsEnabled: root.renderStats
        mapType: root.mapType
    }

    MapPositionTracker {
        id: _positionTracker

        gcsPosition: QGroundControl.positionManager.gcsPosition
        vehicleCoordinate: root._activeVehicleCoordinate
        centerGCSWhenVehicleValid: QGroundControl.settingsManager.flyViewSettings.keepMapCenteredOnVehicle.rawValue
        userInteracting: panHandler.active || orbitHandler.active || shiftOrbitHandler.active
                         || lookHandler.active || metaLookHandler.active || pinchHandler.active
        animating: recenterAnimation.running

        onCenterMap: (coordinate, firstPosition, isVehicle) => {
            recenterAnimation.stop()
            // The vehicle solve depends on the distance, so apply the initial zoom first
            if (firstPosition) {
                geoCamera.distance = geoCamera.distanceForZoomLevel(QGroundControl.flightMapInitialZoom)
            }
            geoCamera.center = isVehicle ? root._centerForVehicle(coordinate) : coordinate
        }

        onKeepVehicleCenteredChanged: root._enforceVehicleFollowZoomLimit()

        onRecenterVehicleTo: (screenPoint) => {
            recenterAnimation.stop()
            recenterAnimation.from = geoCamera.center
            recenterAnimation.to = root._centerForCoordinateAt(root._trackedVehicleCoordinate, screenPoint)
            recenterAnimation.start()
        }
    }

    Timer {
        interval: 500
        running: root.visible && root.followOffscreenVehicle
        repeat: true
        onTriggered: {
            const screenPos = geoScene.screenPositionFor(root._trackedVehicleCoordinate)
            // Unprojectable (behind camera) counts as off-screen: recenter
            const vehiclePoint = (screenPos === undefined) ? Qt.point(-1, -1) : screenPos
            _positionTracker.evaluateOccluderFollow(vehiclePoint, root.followViewportRect, root.followOccluders)
        }
    }

    // Pointer-event floor: consumes the presses, hovers
    // and wheel the gesture handlers leave unaccepted, so UI stacked behind a
    // full-screen map cannot react to them, race the handlers for the drag grab
    // (which kills panning), or set its cursor through the map. Stacked below
    // the View3D so the handlers keep first claim, and stealing stays allowed
    // (unlike DeadMouseArea): taking the grab at the drag threshold is how the
    // handlers activate over it. Receiving a press is also what lets the
    // handlers take it over (see _pressReachedFloor).
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: Qt.ArrowCursor
        onPressed: root._pressReachedFloor = true
        // Also reset here: a press no gesture picked up never reaches _gestureGrabChanged
        onReleased: root._pressReachedFloor = false
        onWheel: (wheel) => { wheel.accepted = true }
    }

    View3D {
        id: viewport
        objectName: "geoMapViewport"
        anchors.fill: parent

        environment: SceneEnvironment {
            clearColor: "#1a2028"
            backgroundMode: SceneEnvironment.Color
            // Distance haze toward the background color hides the far-field
            // LOD rings at the patch range edge
            fog: Fog {
                enabled: true
                color: "#1a2028"
                depthEnabled: true
                depthNear: 10 * geoCamera.distance
                depthFar: (patchModel.maxRangeMultiplier + 1) * geoCamera.distance
            }
        }

        DirectionalLight {
            eulerRotation.x: -60
            ambientColor: Qt.rgba(0.4, 0.4, 0.4, 1.0)
        }

        // Scene camera fully driven by the GeoMapCamera pose. Clip planes
        // scale with distance so the surface stays visible from close-up
        // through whole-earth views.
        PerspectiveCamera {
            id: sceneCamera
            objectName: "geoMapSceneCamera"
            position: geoCamera.scenePosition
            rotation: geoCamera.sceneRotation
            fieldOfView: geoCamera.verticalFieldOfView
            clipNear: geoCamera.clipNear
            // Ray length to the farthest retained ground point is at most
            // maxRange + camera height <= (maxRangeMultiplier + 1) * distance
            clipFar: Math.max(100000, geoCamera.distance * (patchModel.maxRangeMultiplier + 1))
        }

        // One surface patch per active SurfaceModel entry: draped tile
        // imagery once delivered, LOD-colored fallback while loading.
        // The shared z-scale converts true-meter heights into mercator scene
        // units (verticalScale) and animates terrain flat<->full during the
        // 2D/3D mode transition (terrainScale) without geometry rebuilds:
        // one binding here instead of one per delegate (delegate creation
        // cost dominates patch churn, and transitions re-evaluated it N
        // times per frame). Never exactly 0: a singular scale breaks the
        // normal matrix.
        Node {
            scale: Qt.vector3d(1, 1, Math.max(0.0001, geoScene.terrainScale * geoScene.verticalScale))

            Repeater3D {
                model: patchModel
                delegate: Model {
                    id: patchDelegate
                    objectName: "geoMapPatchDelegate"
                    required property real centerX
                    required property real centerY
                    required property real span
                    required property int zoomLevel
                    required property var heights
                    required property bool covered
                    required property var edgeLodDeltas
                    required property var tileImage
                    required property bool hasTileImage

                    // A covered pending patch stays hidden: its empty flat grid
                    // would z-fight the retained retiring cover
                    visible: !covered
                    position: Qt.vector3d(centerX, centerY, 0)
                    geometry: PatchGeometry {
                        gridSize: patchModel.gridSize
                        span: patchDelegate.span
                        heights: patchDelegate.heights
                        edgeLodDeltas: patchDelegate.edgeLodDeltas
                    }

                    Texture {
                        id: patchTexture
                        // Clamp: default Repeat wrap bleeds opposite-edge texels
                        // at UV 0/1, drawing 1-px seams on every patch border
                        tilingModeHorizontal: Texture.ClampToEdge
                        tilingModeVertical: Texture.ClampToEdge
                        textureData: PatchTextureData {
                            image: patchDelegate.tileImage
                        }
                    }

                    materials: [
                        DefaultMaterial {
                            cullMode: Material.NoCulling
                            // Unlit: tiles carry their own shading, and lighting
                            // would show the per-patch normal seams
                            lighting: DefaultMaterial.NoLighting
                            diffuseMap: patchDelegate.hasTileImage ? patchTexture : null
                            // Loading fallback: quiet neutral when imagery is on
                            // (LOD flash on zoom); LOD checker colors in debug mode
                            diffuseColor: patchDelegate.hasTileImage
                                          ? "white"
                                          : (patchModel.mapType !== ""
                                             ? "#3a4048"
                                             : root._lodColor(patchDelegate.centerX, patchDelegate.centerY,
                                                              patchDelegate.span, patchDelegate.zoomLevel))
                        }
                    ]
                }
            }
        }

        // Map item 3D content (GeoMapItem delegate3D instances). Sibling of
        // the terrain node: items pre-scale their own z, and the terrain
        // z-scale would squash models during the 2D/3D transition.
        Node {
            id: mapContent3D
        }

        // Gestures (Google Earth semantics): the ground point under the cursor
        // at gesture start stays under the cursor throughout. Any gesture
        // completes a running mode/compass animation to its end state so
        // the two never fight over the same pose properties.
        DragHandler {
            id: panHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            acceptedButtons: Qt.LeftButton
            // Plain drag only: Shift/Ctrl+left-drag are the orbit/look gestures below
            acceptedModifiers: Qt.NoModifier
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                    // Anchor at the current position, not pressPosition: after a
                    // two-finger pinch drops to one finger this handler re-activates
                    // with a stale pressPosition, and anchoring there jumps the map.
                    geoCamera.beginPan(centroid.position, root._surfaceZAt(centroid.position))
                }
            }
            onCentroidChanged: {
                if (active) {
                    geoCamera.panTo(centroid.position)
                }
            }
        }

        // Right/middle-drag orbits about the pressed ground point: full width =
        // 360 deg heading, full height = 180 deg tilt.
        // Mouse/touchpad only: acceptedButtons doesn't filter touch points, so
        // without acceptedDevices this handler steals single-finger drags from
        // panHandler on touchscreens (touch orbits via PinchHandler twist instead).
        // TouchPad keeps trackpad secondary-click drag working.
        DragHandler {
            id: orbitHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            enabled: root.rotationGesturesEnabled
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedButtons: Qt.RightButton | Qt.MiddleButton
            // Unmodified only: macOS synthesizes Ctrl+left-click as a right-click
            // (carrying MetaModifier), which must fall through to metaLookHandler
            acceptedModifiers: Qt.NoModifier
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                    geoCamera.beginOrbit(centroid.pressPosition, root._surfaceZAt(centroid.pressPosition))
                    // Apply motion accumulated before activation: a short drag
                    // can activate and release with no further centroid change
                    geoCamera.orbitTo(centroid.position)
                }
            }
            onCentroidChanged: {
                if (active) {
                    geoCamera.orbitTo(centroid.position)
                }
            }
        }

        WheelHandler {
            target: null
            // WheelHandler's default acceptedDevices=Mouse silently drops scroll events on several platforms:
            //   - Linux/Wayland (QTBUG-112394 / QTBUG-112432): the Wayland protocol exposes no way to tell a
            //     mouse from a trackpad, so Qt registers all pointer devices as TouchPad.
            //   - xcb / XWayland: Wayland pointer events are translated back to X11 and the device type is
            //     lost: physical mouse scroll events arrive as PointerDevice.TouchPad.
            //   - macOS (cocoa): trackpad scroll events are correctly reported as PointerDevice.TouchPad, which
            //     the Mouse-only default excludes.
            // Accepting both Mouse and TouchPad on all platforms is harmless and covers every case.
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                root.completeCameraAnimations()
                geoCamera.zoom(event.angleDelta.y, point.position)
            }
        }

        // Shift+left-drag orbits about the pressed ground point, same as
        // right/middle-drag (keyboard-modifier alternative for one-button mice)
        DragHandler {
            id: shiftOrbitHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            enabled: root.rotationGesturesEnabled
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedButtons: Qt.LeftButton
            acceptedModifiers: Qt.ShiftModifier
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                    geoCamera.beginOrbit(centroid.pressPosition, root._surfaceZAt(centroid.pressPosition))
                    // Apply motion accumulated before activation (see orbitHandler)
                    geoCamera.orbitTo(centroid.position)
                }
            }
            onCentroidChanged: {
                if (active) {
                    geoCamera.orbitTo(centroid.position)
                }
            }
        }

        // Ctrl+left-drag is first-person look: the camera stays put and the
        // view rotates, like turning your head (Google Earth Ctrl+drag).
        // Drag toward where you want to look.
        DragHandler {
            id: lookHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            enabled: root.rotationGesturesEnabled
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedButtons: Qt.LeftButton
            acceptedModifiers: Qt.ControlModifier
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                    geoCamera.beginLook(centroid.pressPosition)
                    // Apply motion accumulated before activation (see orbitHandler)
                    geoCamera.lookTo(centroid.position)
                }
            }
            onCentroidChanged: {
                if (active) {
                    geoCamera.lookTo(centroid.position)
                }
            }
        }

        // macOS delivers the physical Ctrl key as Qt.MetaModifier (Qt swaps
        // Ctrl/Cmd), so accept it too: Ctrl+drag looks on every platform
        // (and Cmd+drag still works via lookHandler, matching Google Earth).
        // RightButton included because macOS synthesizes Ctrl+left-click as a
        // right-click, so that's the button this drag actually arrives on.
        DragHandler {
            id: metaLookHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            enabled: Qt.platform.os === "osx" && root.rotationGesturesEnabled
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            acceptedModifiers: Qt.MetaModifier
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                    geoCamera.beginLook(centroid.pressPosition)
                    // Apply motion accumulated before activation (see orbitHandler)
                    geoCamera.lookTo(centroid.position)
                }
            }
            onCentroidChanged: {
                if (active) {
                    geoCamera.lookTo(centroid.position)
                }
            }
        }

        // Pinch zooms about the centroid; two-finger twist rotates around it
        // (handler rotation is positive clockwise on screen; heading follows
        // so the world tracks the fingers)
        PinchHandler {
            id: pinchHandler
            target: null
            grabPermissions: root._gestureGrabPermissions
            onGrabChanged: (transition, point) => root._gestureGrabChanged(point)
            enabled: !root.pinchZoomDisabledByVirtualJoysticks
            onActiveChanged: {
                if (active) {
                    root.completeCameraAnimations()
                }
            }
            onScaleChanged: (delta) => geoCamera.zoomBy(1 / delta, centroid.position)
            onRotationChanged: (delta) => {
                if (root.rotationGesturesEnabled) {
                    geoCamera.rotateBy(delta, centroid.position)
                }
            }
        }

        // Plain click/tap: the default DragThreshold gesture policy means any
        // pan drag cancels the tap, so this never fires during camera gestures
        TapHandler {
            acceptedButtons: Qt.LeftButton
            acceptedModifiers: Qt.NoModifier
            onTapped: (eventPoint, button) => root.mapClicked(eventPoint.position)
        }
    }

    // Pivot ring (Google Earth-style): marks the ground point an orbit drag
    // rotates about, visible only while the drag is active. The pivot stays
    // pinned to its press position on screen, so the ring never moves.
    Rectangle {
        id: orbitPivotIndicator
        objectName: "geoMapOrbitPivotIndicator"

        readonly property point _pivot: orbitHandler.active ? orbitHandler.centroid.pressPosition
                                                            : shiftOrbitHandler.centroid.pressPosition

        visible: orbitHandler.active || shiftOrbitHandler.active
        x: _pivot.x - (width / 2)
        y: _pivot.y - (height / 2)
        width: ScreenTools.defaultFontPixelHeight * 1.5
        height: width
        radius: width / 2
        color: "transparent"
        // Dark halo keeps the white ring visible over light imagery
        border.color: Qt.rgba(0, 0, 0, 0.4)
        border.width: (ScreenTools.defaultFontPixelHeight / 8) + 2

        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: width / 2
            color: "transparent"
            border.color: "white"
            border.width: ScreenTools.defaultFontPixelHeight / 8
        }

        Rectangle {
            anchors.centerIn: parent
            width: ScreenTools.defaultFontPixelHeight / 4
            height: width
            radius: width / 2
            color: "white"
        }
    }

    /// Ground station location
    GeoMapItem {
        id: gcsIndicator
        objectName: "geoMapGcsIndicator"

        scene: geoScene
        surfaceModel: patchModel
        coordinate: QGroundControl.positionManager.gcsMarkerPosition
        anchorPoint: Qt.point(gcsImage.width / 2, gcsImage.height / 2)
        width: gcsImage.width
        height: gcsImage.height
        visible: root.showGCSLocation && gcsIndicator.coordinate.isValid
        opacity: QGroundControl.positionManager.gcsPosition.isValid ? 1 : 0.5

        readonly property real _gcsHeading: QGroundControl.positionManager.gcsHeading

        Image {
            id: gcsImage
            source: isNaN(gcsIndicator._gcsHeading) ? "/res/QGCLogoFull.svg" : "/res/QGCLogoArrow.svg"
            antialiasing: true
            fillMode: Image.PreserveAspectFit
            height: ScreenTools.defaultFontPixelHeight * (isNaN(gcsIndicator._gcsHeading) ? 1.75 : 2.5)
            sourceSize.height: height
            transform: Rotation {
                origin.x: gcsImage.width / 2
                origin.y: gcsImage.height / 2
                // Camera heading rotates map north on screen; the arrow follows
                angle: isNaN(gcsIndicator._gcsHeading) ? 0 : gcsIndicator._gcsHeading + geoCamera.heading
            }
        }
    }

    DebugView {
        objectName: "geoMapRenderStats"
        anchors.left: parent.left
        anchors.top: parent.top
        source: viewport
        visible: root.renderStats
        resourceDetailsVisible: true
    }

    NumberAnimation {
        id: tiltAnimation
        target: geoCamera
        property: "tilt"
        duration: root.cameraAnimationMs
        easing.type: Easing.InOutQuad
    }

    NumberAnimation {
        id: headingAnimation
        target: geoCamera
        property: "heading"
        duration: root.cameraAnimationMs
        easing.type: Easing.InOutQuad
    }

    NumberAnimation {
        id: terrainAnimation
        target: geoScene
        property: "terrainScale"
        duration: root.cameraAnimationMs
        easing.type: Easing.InOutQuad
    }

    CoordinateAnimation {
        id: recenterAnimation
        target: geoCamera
        property: "center"
        duration: 1000
        easing.type: Easing.InOutQuad
    }

    // Single transition path for every mode writer (button, goTo2D/3D,
    // C++): mode changes always animate tilt and terrain to the mode's
    // targets, so camera state and terrain displacement cannot desync
    Connections {
        target: geoCamera
        function onModeChanged() {
            tiltAnimation.stop()
            tiltAnimation.to = root._defaultTiltForMode(geoCamera.mode)
            tiltAnimation.start()
            terrainAnimation.stop()
            terrainAnimation.to = root._terrainScaleForMode(geoCamera.mode)
            terrainAnimation.start()
        }
        function onDistanceChanged() {
            root._enforceVehicleFollowZoomLimit()
        }
        // The followed vehicle's centering offset depends on heading, tilt and rendered height
        function onHeadingChanged() {
            _positionTracker.centerVehicleIfFollowing()
        }
        function onTiltChanged() {
            _positionTracker.centerVehicleIfFollowing()
        }
        function onCenterElevationChanged() {
            root._enforceVehicleFollowZoomLimit()
        }
        function onCenterChanged() {
            root._updateCenterElevation()
        }
    }

    Connections {
        target: patchModel
        // A refined pivot height moves the followed vehicle's centering offset. Recentering from
        // onCenterElevationChanged instead would loop, since each recenter moves the pivot again
        function onTerrainDataChanged() {
            root._updateCenterElevation()
            root._updateHomeTerrainBias()
            _positionTracker.centerVehicleIfFollowing()
        }
    }

    Connections {
        target: geoScene
        function onTerrainScaleChanged() {
            root._updateCenterElevation()
            _positionTracker.centerVehicleIfFollowing()
        }
        // verticalScale depends on the scene origin
        function onSceneOriginChanged() {
            root._updateCenterElevation()
            _positionTracker.centerVehicleIfFollowing()
        }
    }

    Connections {
        target: root._activeVehicle
        function onHomePositionChanged() {
            root._updateHomeTerrainBias()
        }
    }
}
