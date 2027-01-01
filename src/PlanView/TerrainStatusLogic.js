.pragma library

// The round step (1, 2 or 5 times a power of ten) which puts at most maxCount values into range
function roundStep(range, maxCount) {
    if (!(range > 0) || !(maxCount >= 1)) {
        return 0
    }
    const rough = range / maxCount
    const magnitude = Math.pow(10, Math.floor(Math.log10(rough)))
    for (const multiple of [1, 2, 5]) {
        if (rough <= multiple * magnitude * (1 + 1e-9)) {
            return multiple * magnitude
        }
    }
    return 10 * magnitude
}

// Round values from minimum to maximum, both included
function axisValues(minimum, maximum, maxCount) {
    const step = roundStep(maximum - minimum, maxCount)
    const values = []
    if (step > 0) {
        for (let i = Math.ceil(minimum / step - 1e-9); i * step <= maximum + (step * 1e-9); i++) {
            values.push(i * step)
        }
    }
    return values
}

// Never overstates the room there is: 44.9 is 44 above ground, and -58.3 is 59 below it
function roundedClearance(clearance) {
    return Math.floor(clearance + 0.05)
}

// The part of the mission in view is { begin, end }, within 0 to total

function movedView(view, total, offset) {
    const length = Math.min(view.end - view.begin, total)
    const begin = Math.max(0, Math.min(view.begin + offset, total - length))
    return { begin: begin, end: begin + length }
}

// Keeps the place of anchor on screen. A factor above 1 zooms in.
function zoomedView(view, total, factor, anchor, minimumLength) {
    const length = view.end - view.begin
    if (!(length > 0)) {
        return view
    }
    const newLength = Math.min(total, Math.max(length / factor, Math.min(minimumLength, total)))
    const begin = anchor - ((anchor - view.begin) * newLength / length)
    return movedView({ begin: begin, end: begin + newLength }, total, 0)
}

// Moves only when distance isn't in view already, and then puts it in the middle
function viewShowing(view, total, distance) {
    if (distance >= view.begin && distance <= view.end) {
        return view
    }
    return movedView(view, total, distance - ((view.begin + view.end) / 2))
}

// Where a label is centered so that it stays inside the row at its ends
function labelCenter(center, width, rowWidth) {
    return Math.max(width / 2, Math.min(center, rowWidth - (width / 2)))
}

// Which waypoint numbers to show so that none overlap. labels are { center, width, number, priority, inView }: the ones
// with a priority are shown first, the highest before the others. Of the rest every 2nd, 5th, 10th and so on is shown.
function labelsShown(labels, gap) {
    const shown = labels.map(() => false)
    const overlap = (a, b) => Math.abs(a.center - b.center) < ((a.width + b.width) / 2) + gap
    const showIfFree = (index) => {
        shown[index] = !labels.some((label, i) => shown[i] && overlap(label, labels[index]))
    }

    const indices = labels.map((label, index) => index).filter(index => labels[index].inView)
    indices.filter(index => labels[index].priority > 0)
           .sort((a, b) => labels[b].priority - labels[a].priority)
           .forEach(showIfFree)

    const rest = indices.filter(index => !(labels[index].priority > 0))
    const fits = (candidates) => candidates.every((index, i) => i === 0 || !overlap(labels[candidates[i - 1]], labels[index]))
    let candidates = rest
    for (let magnitude = 1; !fits(candidates) && candidates.length > 0; magnitude *= 10) {
        for (const multiple of [2, 5, 10]) {
            candidates = rest.filter(index => labels[index].number % (multiple * magnitude) === 0)
            if (fits(candidates)) {
                break
            }
        }
    }
    candidates.forEach(showIfFree)
    return shown
}

// Index of the waypoint nearest to distance, -1 without any. The whole span of a pattern belongs to it.
function nearestWaypoint(waypoints, distance) {
    let nearest = -1
    let nearestOffset = Infinity
    for (let i = 0; i < waypoints.length; i++) {
        const offset = Math.max(waypoints[i].begin - distance, distance - waypoints[i].end, 0)
        if (offset < nearestOffset) {
            nearest = i
            nearestOffset = offset
        }
    }
    return nearest
}

const HeadlineFull = "full"
const HeadlineShort = "short"
const HeadlineHidden = "hidden"

// How to show each part of the headline in the space there is. parts are { fullWidth, shortWidth }, the most important
// first: the later ones are shortened first, then left out. The first one is always shown.
function headlineLayout(parts, spacing, available) {
    const layout = parts.map(() => HeadlineFull)
    const width = () => parts.reduce((sum, part, i) => {
        const partWidth = layout[i] === HeadlineFull ? part.fullWidth : part.shortWidth
        return layout[i] === HeadlineHidden ? sum : sum + partWidth + (i > 0 ? spacing : 0)
    }, 0)
    for (const state of [HeadlineShort, HeadlineHidden]) {
        for (let i = parts.length - 1; i > 0 && width() > available; i--) {
            layout[i] = state
        }
    }
    if (parts.length > 0 && width() > available) {
        layout[0] = HeadlineShort
    }
    return layout
}
