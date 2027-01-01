import QtQuick
import QtTest

import "../../../../src/GeoMap/GeoMapAltitude.js" as GeoMapAltitude

/// Tests where GeoMap draws a mission item while its terrain query is pending, and where a dragged marker lands.
TestCase {
    name: "GeoMapAltitudeTest"

    function test_displayAmsl_data() {
        return [
            { tag: "knownAltitudeIsKept", amsl: 250, agl: 50, terrainHeight: 100, terrainBias: 0, expected: 250 },
            { tag: "knownAltitudeIgnoresBias", amsl: 250, agl: 50, terrainHeight: 100, terrainBias: 10, expected: 250 },
            { tag: "pendingStandsAboveTerrain", amsl: NaN, agl: 50, terrainHeight: 100, terrainBias: 0, expected: 150 },
            { tag: "pendingRemovesRenderBias", amsl: NaN, agl: 50, terrainHeight: 100, terrainBias: 10, expected: 140 },
            { tag: "pendingWithoutAglStandsOnTerrain", amsl: NaN, agl: NaN, terrainHeight: 100, terrainBias: 0, expected: 100 },
            { tag: "pendingWithoutTerrainUsesAgl", amsl: NaN, agl: 50, terrainHeight: NaN, terrainBias: 0, expected: 50 },
            { tag: "pendingWithoutAnythingIsSeaLevel", amsl: NaN, agl: NaN, terrainHeight: NaN, terrainBias: 0, expected: 0 },
        ]
    }

    function test_displayAmsl(data) {
        compare(GeoMapAltitude.displayAmsl(data.amsl, data.agl, data.terrainHeight, data.terrainBias), data.expected)
    }

    // Camera looking down at 45 degrees: the cursor at screen x is over ground position x - z at height z
    function _camera(maxValidZ) {
        return {
            coordinateAtScreenPoint: function (target, z) {
                return { isValid: z <= maxValidZ, x: target.x - z, z: z }
            }
        }
    }

    // A step from low ground (x < 50) up to 100 m
    function _stepHeight(coordinate) {
        return coordinate.x < 50 ? 0 : 100
    }

    function test_coordinateUnderCursor_data() {
        return [
            { tag: "constantHeightPicksAtTheMarkerHeight", heightAt: null, maxValidZ: 1000, x: 200, z: 0 },
            { tag: "markerMovesToTheHeightUnderTheCursor", heightAt: _stepHeight, maxValidZ: 1000, x: 100, z: 100 },
            { tag: "unpickableHeightKeepsTheLastPick", heightAt: _stepHeight, maxValidZ: 50, x: 200, z: 0 },
        ]
    }

    function test_coordinateUnderCursor(data) {
        const coordinate = GeoMapAltitude.coordinateUnderCursor(_camera(data.maxValidZ), Qt.point(200, 0), 0, 1, data.heightAt)
        compare(coordinate.x, data.x)
        compare(coordinate.z, data.z)
    }

    // A leg along x, as "level:x,x,x" per piece
    function test_coloredPieces_data() {
        const leg = [0, 50, 100]
        return [
            { tag: "nothingToMark", points: leg, stretches: [], expected: ["0:0,50,100"] },
            { tag: "wholeLeg", points: leg, stretches: [{ begin: 0, end: 1, hit: true }], expected: ["1:0,50,100"] },
            { tag: "partOfTheLeg", points: leg, stretches: [{ begin: 0.25, end: 0.75, hit: false }], expected: ["0:0,25", "2:25,50,75", "0:75,100"] },
            { tag: "touchingStretches", points: leg, stretches: [{ begin: 0, end: 0.5, hit: false }, { begin: 0.5, end: 0.75, hit: true }],
              expected: ["2:0,50", "1:50,75", "0:75,100"] },
            { tag: "legWithoutLength", points: [10, 10], stretches: [{ begin: 0, end: 1, hit: true }], expected: ["1:10,10"] },
            { tag: "lowLegWithoutLength", points: [10, 10], stretches: [{ begin: 0, end: 1, hit: false }], expected: ["2:10,10"] },
        ]
    }

    function test_coloredPieces(data) {
        const pieces = GeoMapAltitude.coloredPieces(data.points, data.stretches, (from, to) => Math.abs(to - from),
                                                    (from, to, fraction) => from + ((to - from) * fraction))
        compare(pieces.map(piece => piece.level + ":" + piece.points.join(",")), data.expected)
    }

    // The terrain is picked at the scale it is drawn at: flat in 2D, where the terrain scale is 0
    function test_groundCoordinateUnderCursor_data() {
        return [
            { tag: "flatIn2D", terrainScale: 0, expectedScale: 0 },
            { tag: "exaggeratedIn3D", terrainScale: 1, expectedScale: 2 },
        ]
    }

    function test_groundCoordinateUnderCursor(data) {
        const scene = { camera: "camera", verticalScale: 2, terrainScale: data.terrainScale }
        const surfaceModel = {
            surfaceCoordinateAtScreenPoint: function (camera, target, scale) {
                return { camera: camera, target: target, scale: scale }
            }
        }
        const picked = GeoMapAltitude.groundCoordinateUnderCursor(scene, surfaceModel, Qt.point(3, 4))
        compare(picked.camera, "camera")
        compare(picked.target, Qt.point(3, 4))
        compare(picked.scale, data.expectedScale)
    }

    function test_subdividedPath_data() {
        return [
            { tag: "longLegGetsEvenlySpacedPoints", points: [0, 100, 130], spacing: 40, expected: [0, 100 / 3, 200 / 3, 100, 130] },
            { tag: "legOfTheSpacingIsKept", points: [0, 40], spacing: 40, expected: [0, 40] },
            { tag: "backwardsLeg", points: [100, 0], spacing: 50, expected: [100, 50, 0] },
            { tag: "noSpacingKeepsThePoints", points: [0, 100], spacing: 0, expected: [0, 100] },
            { tag: "singlePoint", points: [7], spacing: 40, expected: [7] },
            { tag: "noPoints", points: [], spacing: 40, expected: [] },
        ]
    }

    function test_subdividedPath(data) {
        const path = GeoMapAltitude.subdividedPath(data.points, data.spacing, (from, to) => Math.abs(to - from),
                                                   (from, to, fraction) => from + ((to - from) * fraction))
        compare(path.length, data.expected.length)
        for (let i = 0; i < path.length; i++) {
            fuzzyCompare(path[i], data.expected[i], 1e-9)
        }
    }

    function test_legAtFraction_data() {
        return [
            { tag: "singleLeg", pointCount: 2, fraction: 0.25, index: 0, legFraction: 0.25 },
            { tag: "insideALaterLeg", pointCount: 5, fraction: 0.7, index: 2, legFraction: 0.8 },
            { tag: "onAPointStartsTheNextLeg", pointCount: 5, fraction: 0.5, index: 2, legFraction: 0 },
            { tag: "endOfThePath", pointCount: 5, fraction: 1, index: 3, legFraction: 1 },
            { tag: "startOfThePath", pointCount: 5, fraction: 0, index: 0, legFraction: 0 },
        ]
    }

    function test_legAtFraction(data) {
        const leg = GeoMapAltitude.legAtFraction(data.pointCount, data.fraction)
        compare(leg.index, data.index)
        fuzzyCompare(leg.fraction, data.legFraction, 1e-9)
    }

    function test_splineVerticalShape_data() {
        return [
            { tag: "straightRampHasNoShape", altitudes: [100, 110, 120], index: 1, expected: 0 },
            { tag: "bulgeAboveRamp", altitudes: [100, 125, 120], index: 1, expected: 15 },
            { tag: "dipBelowRamp", altitudes: [100, 100, 100, 130], index: 2, expected: -20 },
            { tag: "unknownSampleIsFlat", altitudes: [100, NaN, 120], index: 1, expected: 0 },
            { tag: "unknownEndpointIsFlat", altitudes: [NaN, 125, 120], index: 1, expected: 0 },
        ]
    }

    function test_splineVerticalShape(data) {
        const samples = data.altitudes.map(altitude => ({ altitude: altitude }))
        compare(GeoMapAltitude.splineVerticalShape(samples, data.index), data.expected)
    }

    // Terrain is 100 m at the start of the leg, 150 m at its end and 120 m under the middle sample
    function test_drapedSplineAltitude_data() {
        return [
            { tag: "constantClearanceFollowsTerrain", altitudes: [150, 175, 200], startAltitude: 150, expected: 170 },
            { tag: "curveShapeIsAdded", altitudes: [150, 185, 200], startAltitude: 150, expected: 180 },
            { tag: "startsAtFirstSampleAfterClimbFromHome", altitudes: [150, 175, 200], startAltitude: 100, expected: 170 },
            { tag: "unknownSamplesUseTheEndpointAltitudes", altitudes: [NaN, NaN, NaN], startAltitude: 150, expected: 170 },
        ]
    }

    function test_drapedSplineAltitude(data) {
        const samples = data.altitudes.map(altitude => ({ altitude: altitude }))
        compare(GeoMapAltitude.drapedSplineAltitude(samples, 1, data.startAltitude, 200, 100, 150, 120), data.expected)
    }
}
