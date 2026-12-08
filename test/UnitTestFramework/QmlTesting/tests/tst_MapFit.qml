import QtQuick
import QtTest

import "../../../../src/FlightMap/Widgets/MapFit.js" as MapFit

/// Tests the region MapFitFunctions.qml fits the map to.
TestCase {
    name: "MapFitTest"

    // west and east are longitudes of the region's edges; width is how far east of west the east edge is
    function test_longitudeRange_data() {
        return [
            { tag: "onePoint", longitudes: [8.5], west: 8.5, east: 8.5, width: 0 },
            { tag: "eastOfGreenwich", longitudes: [8.5, 8.7, 8.6], west: 8.5, east: 8.7, width: 0.2 },
            { tag: "acrossGreenwich", longitudes: [1, -1], west: -1, east: 1, width: 2 },
            { tag: "acrossTheAntimeridian", longitudes: [179.99, -179.99], west: 179.99, east: -179.99, width: 0.02 },
            { tag: "acrossTheAntimeridianInAnyOrder", longitudes: [-179.95, 179.97, -179.99, 179.99],
              west: 179.97, east: -179.95, width: 0.08 },
            // 180 and -180 are one meridian, reported as -180
            { tag: "onTheAntimeridianBothWays", longitudes: [180, -180, 179.9], west: 179.9, east: -180, width: 0.1 },
            { tag: "moreThanHalfTheWorld", longitudes: [-100, 0, 100], west: -100, east: 100, width: 200 },
        ]
    }

    function test_longitudeRange(data) {
        const range = MapFit.longitudeRange(data.longitudes)
        fuzzyCompare(range.west, data.west, 1e-9)
        fuzzyCompare(range.west + range.width, range.west + data.width, 1e-9)
        fuzzyCompare(MapFit.wrapLongitude(range.west + range.width), data.east, 1e-9)
    }

    // Degrees of longitude that a latitude is north of the equator on the map, which is Web Mercator
    function _mercatorDegrees(latitude) {
        return Math.log(Math.tan((Math.PI / 4) + (latitude * Math.PI / 360))) * 180 / Math.PI
    }

    function _pixelsPerDegree(region, mapWidth, mapHeight) {
        const width = (region.east - region.west) + ((region.east < region.west) ? 360 : 0)
        return Math.min(mapWidth / width,
                        mapHeight / (_mercatorDegrees(region.north) - _mercatorDegrees(region.south)))
    }

    // Where a north-up map of mapWidth by mapHeight pixels draws a coordinate when it is fit to region: the map
    // shows all of the region, centered, at the scale of whichever of its width and height fills the map
    function _screenPoint(region, mapWidth, mapHeight, coordinate) {
        const width = (region.east - region.west) + ((region.east < region.west) ? 360 : 0)
        const top = _mercatorDegrees(region.north)
        const bottom = _mercatorDegrees(region.south)
        const scale = _pixelsPerDegree(region, mapWidth, mapHeight)
        const centerLongitude = region.west + (width / 2)
        return Qt.point((mapWidth / 2) + (MapFit.wrapLongitude(coordinate.longitude - centerLongitude) * scale),
                        (mapHeight / 2) - ((_mercatorDegrees(coordinate.latitude) - ((top + bottom) / 2)) * scale))
    }

    // The tools cover the fractions of the map given to its left, right, top and bottom. expected are the indices
    // of the coordinates that the fit is to.
    function test_planIsFitToTheFreeArea_data() {
        const square = [{ latitude: 10, longitude: 20 }, { latitude: 12, longitude: 22 }]
        const tall = [{ latitude: 10, longitude: 20 }, { latitude: 14, longitude: 20.5 }]
        const wide = [{ latitude: 10, longitude: 20 }, { latitude: 10.5, longitude: 26 }]
        const overTheAntimeridian = [{ latitude: 10, longitude: 178 }, { latitude: 12, longitude: -178 }]
        return [
            { tag: "noTools", coordinates: square, left: 0, right: 0, top: 0, bottom: 0 },
            { tag: "panelOverTheRightHalf", coordinates: square, left: 0, right: 0.5, top: 0, bottom: 0 },
            { tag: "toolsOnEverySide", coordinates: square, left: 0.25, right: 0.25, top: 0.25, bottom: 0.25 },
            // The height of the plan decides the zoom: the plan is still in the free area to the left
            { tag: "tallPlanBesideAPanel", coordinates: tall, left: 0, right: 0.6, top: 0, bottom: 0 },
            { tag: "widePlanAboveAProfile", coordinates: wide, left: 0, right: 0, top: 0, bottom: 0.6 },
            { tag: "widePlanBesideAPanel", coordinates: wide, left: 0.1, right: 0.5, top: 0, bottom: 0 },
            { tag: "overTheAntimeridian", coordinates: overTheAntimeridian, left: 0, right: 0, top: 0, bottom: 0 },
            { tag: "overTheAntimeridianWithTools", coordinates: overTheAntimeridian, left: 0.25, right: 0.25,
              top: 0, bottom: 0.3 },
            { tag: "roomForToolsIsBeyondTheAntimeridian", coordinates: [{ latitude: 10, longitude: -179 },
                                                                        { latitude: 12, longitude: -175 }],
              left: 0.5, right: 0, top: 0, bottom: 0 },
            // About a hundred meters across: the room left around a plan is more than the plan itself
            { tag: "smallPlanBesideAPanel", coordinates: [{ latitude: 10, longitude: 20 },
                                                          { latitude: 10.001, longitude: 20.001 }],
              left: 0, right: 0.6, top: 0, bottom: 0 },
            { tag: "smallPlanFarNorthEast", coordinates: [{ latitude: 60, longitude: 170 },
                                                          { latitude: 60.002, longitude: 170.003 }],
              left: 0.1, right: 0.4, top: 0, bottom: 0.3 },
            { tag: "singleCoordinateBesideAPanel", coordinates: [{ latitude: 10, longitude: 20 }],
              left: 0, right: 0.6, top: 0, bottom: 0.3 },
            { tag: "onTheEquatorAndThePrimeMeridian", coordinates: [{ latitude: 1, longitude: 1 },
                                                                    { latitude: 0, longitude: 2 },
                                                                    { latitude: 2, longitude: 0 }],
              left: 0, right: 0.5, top: 0, bottom: 0 },
            { tag: "unfinishedItemIsLeftOut", coordinates: square.concat([{ latitude: 0, longitude: 0 }]),
              expected: [0, 1], left: 0, right: 0.5, top: 0, bottom: 0 },
        ]
    }

    function test_planIsFitToTheFreeArea(data) {
        const mapWidth = 800
        const mapHeight = 600
        const viewport = Qt.rect(data.left * mapWidth, data.top * mapHeight,
                                 (1 - data.left - data.right) * mapWidth, (1 - data.top - data.bottom) * mapHeight)
        const region = MapFit.fitRegion(data.coordinates, mapWidth, mapHeight, viewport)
        verify(region.west >= -180 && region.west <= 180)
        verify(region.east >= -180 && region.east <= 180)

        const fitTo = data.expected ? data.expected.map(index => data.coordinates[index]) : data.coordinates
        const points = fitTo.map(coordinate => _screenPoint(region, mapWidth, mapHeight, coordinate))
        const pixels = 3
        for (const point of points) {
            verify(point.x >= viewport.x - pixels && point.x <= viewport.x + viewport.width + pixels,
                   "x " + point.x + " is outside the free area " + viewport)
            verify(point.y >= viewport.y - pixels && point.y <= viewport.y + viewport.height + pixels,
                   "y " + point.y + " is outside the free area " + viewport)
        }
        // The plan is in the middle of the free area, and with the room left around it fills it one way or the other
        const xs = points.map(point => point.x)
        const ys = points.map(point => point.y)
        const planWidth = Math.max(...xs) - Math.min(...xs)
        const planHeight = Math.max(...ys) - Math.min(...ys)
        fuzzyCompare((Math.max(...xs) + Math.min(...xs)) / 2, viewport.x + (viewport.width / 2), pixels)
        fuzzyCompare((Math.max(...ys) + Math.min(...ys)) / 2, viewport.y + (viewport.height / 2), pixels)
        const room = 2 * MapFit.fitMarginDegrees * _pixelsPerDegree(region, mapWidth, mapHeight)
        verify(planWidth + room >= viewport.width - (2 * pixels) || planHeight + room >= viewport.height - (2 * pixels),
               "the plan is " + planWidth + " by " + planHeight + " with " + room + " around it in the free area "
               + viewport)
    }
}
