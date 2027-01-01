import QtQuick
import QtTest

import "../../../../src/PlanView/TerrainStatusLogic.js" as Logic

/// Tests the axis, zoom, waypoint number and headline rules behind TerrainStatus.qml.
TestCase {
    name: "TerrainStatusLogicTest"

    function test_axisValues_data() {
        return [
            { tag: "roundValues", minimum: 0, maximum: 80, count: 4, expected: [0, 20, 40, 60, 80] },
            { tag: "fromBelowZero", minimum: -23, maximum: 104, count: 3, expected: [0, 50, 100] },
            { tag: "startsAtARoundValue", minimum: 487, maximum: 1012, count: 3, expected: [600, 800, 1000] },
            { tag: "smallRange", minimum: 0, maximum: 0.5, count: 5, expected: [0, 0.1, 0.2, 0.3, 0.4, 0.5] },
            { tag: "emptyRange", minimum: 5, maximum: 5, count: 3, expected: [] },
            { tag: "noRoom", minimum: 0, maximum: 5, count: 0, expected: [] },
        ]
    }

    function test_axisValues(data) {
        const values = Logic.axisValues(data.minimum, data.maximum, data.count)
        compare(values.length, data.expected.length)
        values.forEach((value, i) => fuzzyCompare(value, data.expected[i], 1e-9))
    }

    // Never overstates the room there is, above or below ground
    function test_roundedClearance_data() {
        return [
            { tag: "aboveGroundRoundsDown", clearance: 44.9, expected: 44 },
            { tag: "belowGroundRoundsDeeper", clearance: -58.3, expected: -59 },
            { tag: "conversionErrorIsIgnored", clearance: 19.9999, expected: 20 },
        ]
    }

    function test_roundedClearance(data) {
        compare(Logic.roundedClearance(data.clearance), data.expected)
    }

    function test_view_data() {
        const all = { begin: 0, end: 1000 }
        const part = { begin: 400, end: 600 }
        return [
            { tag: "zoomInKeepsTheAnchor", view: Logic.zoomedView(all, 1000, 2, 250, 50), begin: 125, end: 625 },
            { tag: "zoomInStopsAtTheMinimum", view: Logic.zoomedView(part, 1000, 100, 500, 50), begin: 475, end: 525 },
            { tag: "zoomOutStopsAtTheMission", view: Logic.zoomedView(part, 1000, 0.01, 500, 50), begin: 0, end: 1000 },
            { tag: "zoomOutStaysInsideTheMission", view: Logic.zoomedView({ begin: 0, end: 200 }, 1000, 0.5, 200, 50), begin: 0, end: 400 },
            { tag: "missionShorterThanTheMinimum", view: Logic.zoomedView({ begin: 0, end: 20 }, 20, 2, 10, 50), begin: 0, end: 20 },
            { tag: "moveStopsAtTheEnd", view: Logic.movedView(part, 1000, 900), begin: 800, end: 1000 },
            { tag: "moveStopsAtTheBegin", view: Logic.movedView(part, 1000, -900), begin: 0, end: 200 },
            { tag: "inViewDoesNotMove", view: Logic.viewShowing(part, 1000, 590), begin: 400, end: 600 },
            { tag: "outOfViewIsCentered", view: Logic.viewShowing(part, 1000, 700), begin: 600, end: 800 },
        ]
    }

    function test_view(data) {
        compare(data.view.begin, data.begin)
        compare(data.view.end, data.end)
    }

    // Waypoints 1 to count, spacing apart and 10 wide
    function _labels(count, spacing, priorities) {
        const labels = []
        for (let number = 1; number <= count; number++) {
            labels.push({ center: number * spacing, width: 10, number: number, priority: priorities[number] || 0, inView: true })
        }
        return labels
    }

    function test_labelsShown_data() {
        return [
            { tag: "allFit", labels: _labels(4, 20, {}), expected: [1, 2, 3, 4] },
            { tag: "everySecond", labels: _labels(6, 8, {}), expected: [2, 4, 6] },
            { tag: "everyFifth", labels: _labels(12, 4, {}), expected: [5, 10] },
            { tag: "selectedPushesOutItsNeighbor", labels: _labels(12, 4, { 6: 3 }), expected: [6, 10] },
            { tag: "lastIsShownToo", labels: _labels(12, 4, { 12: 1 }), expected: [5, 12] },
            { tag: "selectedBeforeTheLast", labels: _labels(13, 4, { 12: 3, 13: 1 }), expected: [5, 12] },
        ]
    }

    function test_labelsShown(data) {
        const shown = Logic.labelsShown(data.labels, 2)
        compare(data.labels.filter((label, i) => shown[i]).map(label => label.number), data.expected)
    }

    function test_labelsAtTheEndsOfTheRow() {
        const label = (number, x, inView) => ({ center: Logic.labelCenter(x, 20, 200), width: 20, number: number, priority: 0, inView: inView })
        compare([0, 25, 200].map(x => Logic.labelCenter(x, 20, 200)), [10, 25, 190])

        // The first one is moved into the row, over where the second one is
        compare(Logic.labelsShown([label(1, 0, true), label(2, 25, true)], 4), [false, true])
        // Out of view it takes no room
        compare(Logic.labelsShown([label(2, -5, false), label(3, 25, true), label(4, 205, false)], 4), [false, true, false])
    }

    function test_nearestWaypoint_data() {
        const waypoints = [{ begin: 0, end: 0 }, { begin: 100, end: 300 }, { begin: 400, end: 400 }]
        return [
            { tag: "nearest", waypoints: waypoints, distance: 40, expected: 0 },
            { tag: "insideAPattern", waypoints: waypoints, distance: 290, expected: 1 },
            { tag: "pastTheEnd", waypoints: waypoints, distance: 900, expected: 2 },
            { tag: "noWaypoints", waypoints: [], distance: 0, expected: -1 },
        ]
    }

    function test_nearestWaypoint(data) {
        compare(Logic.nearestWaypoint(data.waypoints, data.distance), data.expected)
    }

    function test_headlineLayout_data() {
        const parts = [{ fullWidth: 100, shortWidth: 40 }, { fullWidth: 80, shortWidth: 30 }, { fullWidth: 60, shortWidth: 20 }]
        return [
            { tag: "allFit", available: 260, expected: ["full", "full", "full"] },
            { tag: "lastShortensFirst", available: 259, expected: ["full", "full", "short"] },
            { tag: "thenTheOneBefore", available: 200, expected: ["full", "short", "short"] },
            { tag: "thenTheLastIsLeftOut", available: 150, expected: ["full", "short", "hidden"] },
            { tag: "worstIsAlwaysShown", available: 10, expected: ["short", "hidden", "hidden"] },
        ].map(row => Object.assign(row, { parts: parts }))
    }

    function test_headlineLayout(data) {
        compare(Logic.headlineLayout(data.parts, 10, data.available), data.expected)
    }
}
