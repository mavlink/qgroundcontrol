#include "DrapedPolygon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <mapbox/earcut.hpp>
#include <optional>
#include <utility>
#include <vector>

#include <QtCore/QRectF>
#include <QtCore/QVarLengthArray>

namespace DrapedPolygon {

namespace {

using Corners = std::array<QPointF, 3>;

/// Positions along an edge closer than this are one point
constexpr double kSameFraction = 1e-9;

/// Bands and columns of a shape's grid, at most
constexpr int kMaxGridSize = 256;

double cross(const QPointF& origin, const QPointF& a, const QPointF& b)
{
    return ((a.x() - origin.x()) * (b.y() - origin.y())) - ((a.y() - origin.y()) * (b.x() - origin.x()));
}

QRectF boundsOf(const Corners& corners)
{
    const auto [minX, maxX] = std::minmax({corners[0].x(), corners[1].x(), corners[2].x()});
    const auto [minY, maxY] = std::minmax({corners[0].y(), corners[1].y(), corners[2].y()});
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

bool boundsOverlap(const QRectF& a, const QRectF& b)
{
    return (a.left() <= b.right()) && (b.left() <= a.right()) && (a.top() <= b.bottom()) && (b.top() <= a.bottom());
}

/// The segment has a point in the rect, edges included
bool segmentTouches(const QPointF& from, const QPointF& to, const QRectF& rect)
{
    double first = 0.0;
    double last = 1.0;
    const auto clipAxis = [&](double start, double delta, double low, double high) {
        if (delta == 0.0) {
            return (start >= low) && (start <= high);
        }
        const double atLow = (low - start) / delta;
        const double atHigh = (high - start) / delta;
        first = std::max(first, std::min(atLow, atHigh));
        last = std::min(last, std::max(atLow, atHigh));
        return first <= last;
    };
    return clipAxis(from.x(), to.x() - from.x(), rect.left(), rect.right()) &&
           clipAxis(from.y(), to.y() - from.y(), rect.top(), rect.bottom());
}

Corners counterClockwise(const Corners& corners)
{
    return (cross(corners[0], corners[1], corners[2]) < 0.0) ? Corners{corners[0], corners[2], corners[1]} : corners;
}

/// Height of the triangle's plane at a point
double heightOn(const PatchMesh::Triangle& triangle, const QPointF& point)
{
    const double area = cross(triangle.corners[0], triangle.corners[1], triangle.corners[2]);
    if (area == 0.0) {
        return triangle.heights[0];
    }
    const double weight1 = cross(triangle.corners[0], point, triangle.corners[2]) / area;
    const double weight2 = cross(triangle.corners[0], triangle.corners[1], point) / area;
    return triangle.heights[0] + ((triangle.heights[1] - triangle.heights[0]) * weight1) +
           ((triangle.heights[2] - triangle.heights[0]) * weight2);
}

/// A simple polygon as counterclockwise triangles. ring has its outer ring first, then its holes: ringStarts is where
/// each of them starts.
QList<Corners> triangulate(const QList<QPointF>& ring, const QList<qsizetype>& ringStarts)
{
    std::vector<std::vector<std::array<double, 2>>> polygon(static_cast<size_t>(ringStarts.count()));
    for (qsizetype i = 0; i < ringStarts.count(); i++) {
        const qsizetype end = ((i + 1) < ringStarts.count()) ? ringStarts[i + 1] : ring.count();
        for (qsizetype vertex = ringStarts[i]; vertex < end; vertex++) {
            polygon[static_cast<size_t>(i)].push_back({ring[vertex].x(), ring[vertex].y()});
        }
    }
    // The indices count through the rings in order, as ring does
    const std::vector<uint32_t> indices = mapbox::earcut<uint32_t>(polygon);

    QList<Corners> triangles;
    triangles.reserve(static_cast<qsizetype>(indices.size() / 3));
    for (size_t i = 0; (i + 2) < indices.size(); i += 3) {
        const Corners corners{ring[indices[i]], ring[indices[i + 1]], ring[indices[i + 2]]};
        if (cross(corners[0], corners[1], corners[2]) != 0.0) {
            triangles.append(counterClockwise(corners));
        }
    }
    return triangles;
}

QRectF united(const QRectF& a, const QRectF& b)
{
    return QRectF(QPointF(std::min(a.left(), b.left()), std::min(a.top(), b.top())),
                  QPointF(std::max(a.right(), b.right()), std::max(a.bottom(), b.bottom())));
}

/// The part of the subject triangle inside the clip triangle, both counterclockwise (Sutherland-Hodgman)
QVarLengthArray<QPointF, 8> clipped(const Corners& subject, const Corners& clip)
{
    QVarLengthArray<QPointF, 8> polygon;
    for (const QPointF& corner : subject) {
        polygon.append(corner);
    }
    for (int edge = 0; (edge < 3) && !polygon.isEmpty(); edge++) {
        const QPointF& from = clip[edge];
        const QPointF& to = clip[(edge + 1) % 3];
        QVarLengthArray<QPointF, 8> kept;
        for (qsizetype i = 0; i < polygon.count(); i++) {
            const QPointF& current = polygon[i];
            const QPointF& next = polygon[(i + 1) % polygon.count()];
            const double currentSide = cross(from, to, current);
            const double nextSide = cross(from, to, next);
            if (currentSide >= 0.0) {
                kept.append(current);
            }
            if ((currentSide < 0.0) != (nextSide < 0.0)) {
                kept.append(current + ((next - current) * (currentSide / (currentSide - nextSide))));
            }
        }
        polygon = kept;
    }
    return polygon;
}

/// The lowest and highest x of the triangle within the band of y values; none when it does not reach into the band
std::optional<std::pair<double, double>> xExtentInBand(const Corners& triangle, double bandTop, double bandBottom)
{
    QVarLengthArray<QPointF, 8> polygon;
    for (const QPointF& corner : triangle) {
        polygon.append(corner);
    }
    // sign 1 keeps y >= limit, -1 keeps y <= limit
    for (const auto& [limit, sign] : {std::pair{bandTop, 1.0}, std::pair{bandBottom, -1.0}}) {
        QVarLengthArray<QPointF, 8> kept;
        for (qsizetype i = 0; i < polygon.count(); i++) {
            const QPointF& current = polygon[i];
            const QPointF& next = polygon[(i + 1) % polygon.count()];
            const double currentSide = (current.y() - limit) * sign;
            const double nextSide = (next.y() - limit) * sign;
            if (currentSide >= 0.0) {
                kept.append(current);
            }
            if ((currentSide < 0.0) != (nextSide < 0.0)) {
                kept.append(current + ((next - current) * (currentSide / (currentSide - nextSide))));
            }
        }
        polygon = kept;
    }
    if (polygon.isEmpty()) {
        return std::nullopt;
    }
    double low = polygon[0].x();
    double high = polygon[0].x();
    for (const QPointF& point : polygon) {
        low = std::min(low, point.x());
        high = std::max(high, point.x());
    }
    return std::pair{low, high};
}

/// The ring without a point that repeats the one before it and, when closed, around the end too: the edges on either
/// side of such a point meet there without being neighbors, which would pass for the ring crossing itself. An open
/// path may end where it starts, so its last point stays.
QList<QPointF> withoutRepeatedPoints(const QList<QPointF>& ring, bool closed)
{
    QList<QPointF> points;
    points.reserve(ring.count());
    for (const QPointF& point : ring) {
        if (points.isEmpty() || (point != points.last())) {
            points.append(point);
        }
    }
    while (closed && (points.count() > 1) && (points.last() == points.first())) {
        points.removeLast();
    }
    return points;
}

}  // namespace

Shape::Shape(const QList<QPointF>& ring, bool closed, const QList<QList<QPointF>>& holes)
    : _ring(withoutRepeatedPoints(ring, closed))
    , _closed(closed)
{
    if (!isValid()) {
        return;
    }
    _ringStarts.append(0);
    if (_closed) {
        for (const QList<QPointF>& hole : holes) {
            const QList<QPointF> points = withoutRepeatedPoints(hole, true /* closed */);
            if (points.count() >= 3) {
                _ringStarts.append(_ring.count());
                _ring.append(points);
            }
        }
    }
    _edgeEnds.resize(_ring.count());
    for (qsizetype i = 0; i < _ringStarts.count(); i++) {
        const qsizetype first = _ringStarts[i];
        const qsizetype end = ((i + 1) < _ringStarts.count()) ? _ringStarts[i + 1] : _ring.count();
        for (qsizetype vertex = first; vertex < end; vertex++) {
            _edgeEnds[vertex] = ((vertex + 1) < end) ? (vertex + 1) : first;
        }
    }
    _bounds = QRectF(_ring.first(), _ring.first());
    for (const QPointF& point : std::as_const(_ring)) {
        _bounds = united(_bounds, QRectF(point, point));
    }
    _gridSize = std::clamp(static_cast<int>(std::ceil(std::sqrt(static_cast<double>(_ring.count())))), 1, kMaxGridSize);

    _bandEdges.resize(_gridSize);
    for (qsizetype edge = 0; edge < _edgeCount(); edge++) {
        const double fromY = _ring[edge].y();
        const double toY = _edgeEnd(edge).y();
        for (int band = _band(std::min(fromY, toY)); band <= _band(std::max(fromY, toY)); band++) {
            _bandEdges[band].append(edge);
        }
    }

    // A ring that crosses itself has no area that is in or out of it everywhere; an open path has none to begin with
    if (_closed && !_crossesItself()) {
        _parts = triangulate(_ring, _ringStarts);
    }
    _partBounds.reserve(_parts.count());
    _cellParts.resize(qsizetype(_gridSize) * _gridSize);
    const double bandHeight = _bounds.height() / _gridSize;
    for (qsizetype part = 0; part < _parts.count(); part++) {
        const QRectF bounds = boundsOf(_parts[part]);
        _partBounds.append(bounds);
        // Ear clipping leaves long thin parts: one is listed only in the cells it crosses, not all those of its bounds
        for (int band = _band(bounds.top()); band <= _band(bounds.bottom()); band++) {
            const double bandTop = _bounds.top() + (band * bandHeight);
            const std::optional<std::pair<double, double>> extent =
                xExtentInBand(_parts[part], bandTop, bandTop + bandHeight);
            if (!extent) {
                continue;
            }
            for (int column = _column(extent->first); column <= _column(extent->second); column++) {
                _cellParts[(qsizetype(band) * _gridSize) + column].append(part);
            }
        }
    }
}

bool Shape::_crossesItself() const
{
    const qsizetype count = _ring.count();
    std::vector<int> firstBand(static_cast<size_t>(count));
    for (qsizetype edge = 0; edge < count; edge++) {
        firstBand[static_cast<size_t>(edge)] = _band(std::min(_ring[edge].y(), _edgeEnd(edge).y()));
    }
    for (int band = 0; band < _gridSize; band++) {
        const QList<qsizetype>& edges = _bandEdges[band];
        for (qsizetype i = 0; i < edges.count(); i++) {
            const qsizetype edge = edges[i];
            const QPointF& from = _ring[edge];
            const QPointF& to = _edgeEnd(edge);
            for (qsizetype j = i + 1; j < edges.count(); j++) {
                const qsizetype other = edges[j];
                // Edges that share a vertex meet without crossing; two that share several bands are tested in the first
                if ((_edgeEnds[edge] == other) || (_edgeEnds[other] == edge) ||
                    (band != std::max(firstBand[static_cast<size_t>(edge)], firstBand[static_cast<size_t>(other)]))) {
                    continue;
                }
                const QPointF& otherFrom = _ring[other];
                const QPointF& otherTo = _edgeEnd(other);
                if (((cross(from, to, otherFrom) > 0.0) != (cross(from, to, otherTo) > 0.0)) &&
                    ((cross(otherFrom, otherTo, from) > 0.0) != (cross(otherFrom, otherTo, to) > 0.0))) {
                    return true;
                }
            }
        }
    }
    return false;
}

int Shape::_band(double y) const
{
    if (_bounds.height() <= 0.0) {
        return 0;
    }
    return std::clamp(static_cast<int>(((y - _bounds.top()) / _bounds.height()) * _gridSize), 0, _gridSize - 1);
}

int Shape::_column(double x) const
{
    if (_bounds.width() <= 0.0) {
        return 0;
    }
    return std::clamp(static_cast<int>(((x - _bounds.left()) / _bounds.width()) * _gridSize), 0, _gridSize - 1);
}

bool Shape::_contains(const QPointF& point) const
{
    if ((point.y() < _bounds.top()) || (point.y() > _bounds.bottom())) {
        return false;
    }
    bool inside = false;
    // Only the edges at the height of the point can be on its ray
    for (const qsizetype edge : _bandEdges[_band(point.y())]) {
        const QPointF& from = _ring[edge];
        const QPointF& to = _edgeEnd(edge);
        if (((from.y() > point.y()) != (to.y() > point.y())) &&
            (point.x() < (from.x() + ((to.x() - from.x()) * (point.y() - from.y()) / (to.y() - from.y()))))) {
            inside = !inside;
        }
    }
    return inside;
}

Piece Shape::drape(const QList<PatchMesh::Triangle>& surface, bool withArea) const
{
    Piece piece;
    if (!isValid() || surface.isEmpty()) {
        return piece;
    }
    const bool fill = withArea && !_parts.isEmpty();

    // Few of a polygon's edges come near one batch
    QRectF surfaceBounds = boundsOf(surface.first().corners);
    for (const PatchMesh::Triangle& triangle : surface) {
        surfaceBounds = united(surfaceBounds, boundsOf(triangle.corners));
    }
    QVarLengthArray<qsizetype, 16> edges;
    for (qsizetype i = 0; i < _edgeCount(); i++) {
        if (segmentTouches(_ring[i], _edgeEnd(i), surfaceBounds)) {
            edges.append(i);
        }
    }
    // Away from every edge the batch is all in the polygon or all out of it
    if (edges.isEmpty() && (!fill || !_contains(surface.first().corners[0]))) {
        return piece;
    }

    if (edges.isEmpty()) {
        piece.area.resize(surface.count() * 3);
        Vertex* vertex = piece.area.data();
        for (const PatchMesh::Triangle& triangle : surface) {
            for (int corner = 0; corner < 3; corner++) {
                *vertex++ =
                    Vertex{triangle.corners[corner].x(), triangle.corners[corner].y(), triangle.heights[corner]};
            }
        }
        return piece;
    }
    if (fill) {
        piece.area.reserve(surface.count() * 3);
    }
    // The surface triangle each part was last cut by, so that a part listed in several cells is cut once
    std::vector<qsizetype> cutBy(fill ? static_cast<size_t>(_parts.count()) : 0, -1);
    for (qsizetype index = 0; index < surface.count(); index++) {
        const PatchMesh::Triangle& triangle = surface[index];
        const QRectF bounds = boundsOf(triangle.corners);
        const Corners corners = counterClockwise(triangle.corners);
        bool crossed = false;
        for (const qsizetype edge : edges) {
            const QPointF& from = _ring[edge];
            const QPointF& to = _edgeEnd(edge);
            if (!segmentTouches(from, to, bounds)) {
                continue;
            }
            // The part of the edge over this triangle
            double first = 0.0;
            double last = 1.0;
            for (int side = 0; (side < 3) && (first <= last); side++) {
                const double fromSide = cross(corners[side], corners[(side + 1) % 3], from);
                const double toSide = cross(corners[side], corners[(side + 1) % 3], to);
                if ((fromSide < 0.0) && (toSide < 0.0)) {
                    first = 2.0;
                } else if (fromSide < 0.0) {
                    first = std::max(first, fromSide / (fromSide - toSide));
                } else if (toSide < 0.0) {
                    last = std::min(last, fromSide / (fromSide - toSide));
                }
            }
            if (first <= last) {
                crossed = true;
                for (const double fraction : {first, last}) {
                    piece.crossings.append(
                        Crossing{edge, fraction, heightOn(triangle, from + ((to - from) * fraction))});
                }
            }
        }
        if (!fill) {
            continue;
        }
        // Most triangles have no edge over them: all in the polygon or all out of it
        if (!crossed) {
            if (_contains(triangle.corners[0])) {
                for (int corner = 0; corner < 3; corner++) {
                    piece.area.append(
                        Vertex{triangle.corners[corner].x(), triangle.corners[corner].y(), triangle.heights[corner]});
                }
            }
            continue;
        }
        for (int band = _band(bounds.top()); band <= _band(bounds.bottom()); band++) {
            for (int column = _column(bounds.left()); column <= _column(bounds.right()); column++) {
                for (const qsizetype part : _cellParts[(qsizetype(band) * _gridSize) + column]) {
                    if ((cutBy[static_cast<size_t>(part)] == index) || !boundsOverlap(bounds, _partBounds[part])) {
                        continue;
                    }
                    cutBy[static_cast<size_t>(part)] = index;
                    const QVarLengthArray<QPointF, 8> polygon = clipped(_parts[part], corners);
                    for (qsizetype j = 1; (j + 1) < polygon.count(); j++) {
                        if (cross(polygon[0], polygon[j], polygon[j + 1]) <= 0.0) {
                            continue;
                        }
                        for (const QPointF& point : {polygon[0], polygon[j], polygon[j + 1]}) {
                            piece.area.append(Vertex{point.x(), point.y(), heightOn(triangle, point)});
                        }
                    }
                }
            }
        }
    }
    return piece;
}

QList<Vertex> Shape::outline(const QList<QList<Crossing>>& crossings,
                             const std::function<double(const QPointF&)>& heightAt) const
{
    QList<Vertex> vertices;
    if (!isValid()) {
        return vertices;
    }
    QList<Crossing> all;
    for (const QList<Crossing>& pieceCrossings : crossings) {
        all.append(pieceCrossings);
    }
    std::sort(all.begin(), all.end(), [](const Crossing& a, const Crossing& b) {
        return (a.edge != b.edge) ? (a.edge < b.edge) : (a.fraction < b.fraction);
    });

    qsizetype next = 0;
    qsizetype lineStart = 0;  // of the ring being laid, in vertices
    qsizetype ring = 0;
    std::optional<double> pathEndHeight;  // of an open path's last vertex, where the surface covers it
    for (qsizetype edge = 0; edge < _edgeCount(); edge++) {
        if (((ring + 1) < _ringStarts.count()) && (edge == _ringStarts[ring + 1])) {
            // A hole is a closed line of its own
            ring++;
            vertices.append(vertices[lineStart]);
            vertices.append(Vertex{std::nan(""), std::nan(""), 0.0});
            lineStart = vertices.count();
        }
        const QPointF& from = _ring[edge];
        const QPointF& to = _edgeEnd(edge);
        const bool startsOnSurface =
            (next < all.count()) && (all[next].edge == edge) && (all[next].fraction <= kSameFraction);
        double previousFraction = -1.0;
        if (!startsOnSurface) {
            vertices.append(Vertex{from.x(), from.y(), heightAt ? heightAt(from) : 0.0});
            previousFraction = 0.0;
        }
        for (; (next < all.count()) && (all[next].edge == edge); next++) {
            const Crossing& crossing = all[next];
            const bool atEdgeEnd = crossing.fraction >= (1.0 - kSameFraction);
            // The end of the edge is the start of the next one, which an open path's last edge does not have
            if (atEdgeEnd && !_closed && (edge == (_edgeCount() - 1))) {
                pathEndHeight = crossing.height;
            }
            if (((crossing.fraction - previousFraction) <= kSameFraction) || atEdgeEnd) {
                continue;
            }
            const QPointF point = from + ((to - from) * crossing.fraction);
            vertices.append(Vertex{point.x(), point.y(), crossing.height});
            previousFraction = crossing.fraction;
        }
    }
    if (_closed) {
        vertices.append(vertices[lineStart]);
    } else {
        const QPointF& last = _ring.last();
        vertices.append(Vertex{last.x(), last.y(), pathEndHeight ? *pathEndHeight : (heightAt ? heightAt(last) : 0.0)});
    }
    return vertices;
}

}  // namespace DrapedPolygon
