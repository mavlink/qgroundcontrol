.pragma library

// Altitude (AMSL) to draw a mission item at. Items in a terrain frame report NaN until the terrain query for their
// coordinate answers, and a NaN altitude would be drawn at sea level, below the terrain surface. Until the query
// answers the item stands at its height above the rendered terrain instead.
//
// terrainHeight is the rendered terrain surface height at the item (NaN if unknown) and terrainBias the offset between
// the rendered surface and AMSL, which callers add back to the result. aglAltitude is the item's height above terrain.
function displayAmsl(amsl, aglAltitude, terrainHeight, terrainBias) {
    if (!isNaN(amsl)) {
        return amsl
    }
    const ground = isNaN(terrainHeight) ? 0 : terrainHeight
    return ground - terrainBias + (isNaN(aglAltitude) ? 0 : aglAltitude)
}

// Coordinate of the rendered terrain under the screen point target: where a marker standing on the ground is dragged
// to. Invalid where the point is not over the terrain.
function groundCoordinateUnderCursor(scene, surfaceModel, target) {
    return surfaceModel.surfaceCoordinateAtScreenPoint(scene.camera, target, scene.verticalScale * scene.terrainScale)
}

// Coordinate the screen point target is over, on the horizontal plane at the height of a dragged marker. startZ is the
// marker's scene height. heightAt(coordinate) is the height in meters the marker has at a position, or null when its
// height does not depend on the position. Such a marker moves to the height it has at the picked position, so the pick
// is repeated at that height.
function coordinateUnderCursor(camera, target, startZ, sceneScale, heightAt) {
    let coordinate = camera.coordinateAtScreenPoint(target, startZ)
    if (!heightAt) {
        return coordinate
    }
    for (let round = 0; round < 3 && coordinate.isValid; ++round) {
        const refined = camera.coordinateAtScreenPoint(target, heightAt(coordinate) * sceneScale)
        if (!refined.isValid) {
            break
        }
        coordinate = refined
    }
    return coordinate
}

// Points to draw a path through so that it can follow the ground between its own points: every leg longer than spacing
// gets evenly spaced points in between, at most spacing apart. lengthOf(from, to) answers the length of a leg and
// between(from, to, fraction) a point of it. A spacing of 0 keeps the points.
function subdividedPath(points, spacing, lengthOf, between) {
    const path = []
    for (let i = 0; i < points.length; i++) {
        if (i > 0 && spacing > 0) {
            const steps = Math.ceil(lengthOf(points[i - 1], points[i]) / spacing)
            for (let step = 1; step < steps; step++) {
                path.push(between(points[i - 1], points[i], step / steps))
            }
        }
        path.push(points[i])
    }
    return path
}

// The points of a leg cut into pieces where its color changes: { points, level } with level 0, LevelHit or LevelLow (the
// highlight values of FlightPathGeometry). stretches are { begin, end, hit } in fractions of the leg's length, in order.
// lengthOf and between are those of subdividedPath.
const LevelHit = 1
const LevelLow = 2

function coloredPieces(points, stretches, lengthOf, between) {
    const distances = [0]
    for (let i = 1; i < points.length; i++) {
        distances.push(distances[i - 1] + lengthOf(points[i - 1], points[i]))
    }
    const length = distances[distances.length - 1]
    if (stretches.length === 0) {
        return [{ points: points, level: 0 }]
    }
    if (!(length > 0)) {
        // Straight up or down, which the stretches can't divide
        return [{ points: points, level: stretches.some(stretch => stretch.hit) ? LevelHit : LevelLow }]
    }

    const pointAt = (distance) => {
        let i = 1
        while (i < points.length - 1 && distances[i] < distance) {
            i++
        }
        const segment = distances[i] - distances[i - 1]
        return between(points[i - 1], points[i], segment > 0 ? (distance - distances[i - 1]) / segment : 0)
    }
    const pieces = []
    const addPiece = (begin, end, level) => {
        if (end > begin) {
            pieces.push({
                points: [begin <= 0 ? points[0] : pointAt(begin),
                         ...points.filter((point, i) => distances[i] > begin && distances[i] < end),
                         end >= length ? points[points.length - 1] : pointAt(end)],
                level: level
            })
        }
    }
    let position = 0
    for (const stretch of stretches) {
        addPiece(position, stretch.begin * length, 0)
        addPiece(stretch.begin * length, stretch.end * length, stretch.hit ? LevelHit : LevelLow)
        position = stretch.end * length
    }
    addPiece(position, length, 0)
    return pieces
}

// The leg of a path of pointCount evenly spaced points that is fraction of the way along it: the index of the point the
// leg starts at and how far along the leg that is.
function legAtFraction(pointCount, fraction) {
    const legs = pointCount - 1
    const position = fraction * legs
    const index = Math.min(Math.floor(position), legs - 1)
    return { index: index, fraction: position - index }
}

// Height of spline sample `index` above the straight altitude ramp between the first and last samples: the curve's own
// vertical shape (FlightPathSegment::_hermiteSplinePath), 0 while an altitude is unknown. A terrain-frame spline adds
// this to its height-above-terrain ramp.
function splineVerticalShape(samples, index) {
    const first = samples[0].altitude
    const last = samples[samples.length - 1].altitude
    const shape = samples[index].altitude - (first + ((last - first) * index) / (samples.length - 1))
    return isNaN(shape) ? 0 : shape
}

// Altitude of terrain-frame spline sample `index` draped over the terrain: the height above terrain ramps between the
// leg's ends as on a straight terrain leg, with the curve's own vertical shape on top. startAltitude and endAltitude
// are the altitudes the leg's ends are drawn at, and the terrain heights are those under the two ends and under the
// sample. The spline starts at its first sample, which is above startAltitude after the vertical climb from home, so
// the ramp starts there once that altitude is known.
function drapedSplineAltitude(samples, index, startAltitude, endAltitude, startTerrain, endTerrain, sampleTerrain) {
    const first = samples[0].altitude
    const startAgl = (isNaN(first) ? startAltitude : first) - startTerrain
    const endAgl = endAltitude - endTerrain
    const fraction = index / (samples.length - 1)
    return sampleTerrain + startAgl + ((endAgl - startAgl) * fraction) + splineVerticalShape(samples, index)
}
