.pragma library

// Longitude in [-180, 180). 180 itself comes back as -180, the same meridian.
function wrapLongitude(longitude) {
    return ((((longitude + 180) % 360) + 360) % 360) - 180
}

// The narrowest range of longitudes that holds all of the given ones: its west edge and its width in degrees
// eastward from there. The world repeats east-west, so points to either side of the antimeridian (longitudes near
// 180 and -180) are in a narrow range over it, not one around the rest of the world. The east edge is
// wrapLongitude(west + width). There must be at least one longitude: no points have no range.
function longitudeRange(longitudes) {
    const sorted = longitudes.map(wrapLongitude).sort((a, b) => a - b)
    // The range is the whole circle less the widest gap between neighbors
    let widestGap = (sorted[0] + 360) - sorted[sorted.length - 1]
    let west = sorted[0]
    for (let i = 1; i < sorted.length; i++) {
        const gap = sorted[i] - sorted[i - 1]
        if (gap > widestGap) {
            widestGap = gap
            west = sorted[i]
        }
    }
    return { west: west, width: 360 - widestGap }
}

// Degrees of longitude that a latitude is north of the equator on the map, which is Web Mercator: the map draws a
// degree of longitude and one of these the same size. The poles are beyond the map.
function _mercatorDegrees(latitude) {
    const clamped = Math.max(-85.05112878, Math.min(85.05112878, latitude))
    return Math.log(Math.tan((Math.PI / 4) + (clamped * Math.PI / 360))) * 180 / Math.PI
}

function _latitudeAtMercatorDegrees(mercatorDegrees) {
    const clamped = Math.max(-180, Math.min(180, mercatorDegrees))
    return ((2 * Math.atan(Math.exp(clamped * Math.PI / 180))) - (Math.PI / 2)) * 180 / Math.PI
}

// Room left around the coordinates on every side, in degrees of longitude, so that none of them is on the very edge
// of the free area and a single coordinate has a region around it
const fitMarginDegrees = 0.001

// The region {north, south, west, east}, in degrees, to show across a whole map of mapWidth by mapHeight pixels so
// that the coordinates fill viewport, the part of the map that tools leave free. East is less than west for a region
// over the antimeridian. Coordinates of items that are not complete yet, other than the first, are left out.
//
// The region has the shape of the map, so that a map showing all of it shows exactly it. That holds for a map that
// is north up and seen from above: a rotated or tilted one shows the region, but not in the free part of it. It also
// stops at the north and south edges of the map, near 85 degrees: coordinates that close to an edge are in the
// region, but not in the free part of the map where the room for the tools would be beyond that edge.
function fitRegion(coordinates, mapWidth, mapHeight, viewport) {
    let northLatitude = coordinates[0].latitude
    let southLatitude = northLatitude
    const longitudes = [coordinates[0].longitude]
    for (let i = 1; i < coordinates.length; i++) {
        const latitude = coordinates[i].latitude
        const longitude = coordinates[i].longitude
        if (isNaN(latitude) || isNaN(longitude) || (latitude == 0 && longitude == 0)) {
            continue
        }
        longitudes.push(longitude)
        northLatitude = Math.max(northLatitude, latitude)
        southLatitude = Math.min(southLatitude, latitude)
    }
    const range = longitudeRange(longitudes)
    // Longitude from 0 at the antimeridian eastward
    let west = range.west + 180 - fitMarginDegrees
    let east = range.west + 180 + range.width + fitMarginDegrees
    // As the map draws them, so that the same distance on the map is the same number either way
    let top = _mercatorDegrees(northLatitude) + fitMarginDegrees
    let bottom = _mercatorDegrees(southLatitude) - fitMarginDegrees

    if (viewport.width > 0 && viewport.height > 0) {
        // The coordinates in a rectangle of the shape of the free part of the map
        const width = east - west
        const height = top - bottom
        const shape = viewport.width / viewport.height
        if (width < height * shape) {
            const widen = ((height * shape) - width) / 2
            west -= widen
            east += widen
        } else {
            const heighten = ((width / shape) - height) / 2
            top += heighten
            bottom -= heighten
        }
        // Room for the tools around the edge of the map
        const perPixel = (east - west) / viewport.width
        top += viewport.y * perPixel
        bottom -= (mapHeight - (viewport.y + viewport.height)) * perPixel
        west -= viewport.x * perPixel
        east += (mapWidth - (viewport.x + viewport.width)) * perPixel
    }

    if ((east - west) >= 360) {
        west = 0
        east = 360
    }
    // West is below 0, or east beyond 360, where the region goes over the antimeridian
    return {
        north: _latitudeAtMercatorDegrees(top),
        south: _latitudeAtMercatorDegrees(bottom),
        west: (west < 0) ? wrapLongitude(west - 180) : (west - 180),
        east: (east > 360) ? wrapLongitude(east - 180) : (east - 180)
    }
}
