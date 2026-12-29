#include "BuildingTile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include <mapbox/earcut.hpp>

#include <QtCore/QHash>
#include <QtCore/QPointF>

#include "TileMath.h"

namespace {

using Point = std::array<double, 2>;
using Ring = std::vector<Point>;

double cross(const Point& origin, const Point& a, const Point& b)
{
    return ((a[0] - origin[0]) * (b[1] - origin[1])) - ((a[1] - origin[1]) * (b[0] - origin[0]));
}

bool isCounterClockwise(const Ring& ring)
{
    double doubleArea = 0.0;
    for (size_t i = 1; i + 1 < ring.size(); i++) {
        doubleArea += cross(ring[0], ring[i], ring[i + 1]);
    }
    return doubleArea > 0.0;
}

}  // namespace

QList<BuildingTile> BuildingTile::fromFootprints(const QList<BuildingFootprint>& footprints)
{
    QList<BuildingTile> tiles;
    QHash<TileMath::TileKey, qsizetype> tileIndexes;
    for (const BuildingFootprint& footprint : footprints) {
        if ((footprint.outline.size() < 3) || !(footprint.height > 0.0)) {
            continue;
        }
        const TileMath::TileKey key = TileMath::tileForWorld(TileMath::geoToWorld(footprint.outline.first()), kZoom);
        auto index = tileIndexes.find(key);
        if (index == tileIndexes.end()) {
            const double halfSpan = TileMath::tileSpanAtZoom(kZoom) / 2.0;
            BuildingTile tile;
            tile._anchor = TileMath::worldToGeo(TileMath::tileMinCorner(key) + QPointF(halfSpan, halfSpan));
            index = tileIndexes.insert(key, tiles.size());
            tiles.append(tile);
        }
        tiles[index.value()]._add(footprint);
    }
    tiles.removeIf([](const BuildingTile& tile) { return tile._buildings.isEmpty(); });
    return tiles;
}

void BuildingTile::_add(const BuildingFootprint& footprint)
{
    const QPointF anchorWorld = TileMath::geoToWorld(_anchor);
    const auto localRing = [&anchorWorld](const QList<QGeoCoordinate>& points, bool counterClockwise) {
        Ring ring;
        ring.reserve(static_cast<size_t>(points.size()));
        for (const QGeoCoordinate& point : points) {
            const QPointF world = TileMath::geoToWorld(point);
            ring.push_back({TileMath::unwrapWorldX(world.x(), anchorWorld.x()) - anchorWorld.x(), world.y() - anchorWorld.y()});
        }
        if (isCounterClockwise(ring) != counterClockwise) {
            std::ranges::reverse(ring);
        }
        return ring;
    };

    // Holes run the other way round, so that the outside of every wall is to the right of its edge
    std::vector<Ring> rings{localRing(footprint.outline, true)};
    for (const QList<QGeoCoordinate>& hole : footprint.holes) {
        rings.push_back(localRing(hole, false));
    }

    const std::vector<uint32_t> roofIndices = mapbox::earcut<uint32_t>(rings);
    if (roofIndices.empty()) {
        return;
    }
    Ring points;
    for (const Ring& ring : rings) {
        points.insert(points.end(), ring.begin(), ring.end());
    }

    QList<Vertex> vertices;
    vertices.reserve(static_cast<qsizetype>(roofIndices.size()) + (static_cast<qsizetype>(points.size()) * 6));
    const float roofZ = static_cast<float>(footprint.height);

    for (size_t i = 0; i + 2 < roofIndices.size(); i += 3) {
        std::array<Point, 3> corners{points[roofIndices[i]], points[roofIndices[i + 1]], points[roofIndices[i + 2]]};
        if (cross(corners[0], corners[1], corners[2]) < 0.0) {
            std::swap(corners[1], corners[2]);
        }
        for (const Point& corner : corners) {
            vertices.append({.x = static_cast<float>(corner[0]), .y = static_cast<float>(corner[1]), .z = roofZ, .normalZ = 1.f});
        }
    }

    for (const Ring& ring : rings) {
        for (size_t i = 0; i < ring.size(); i++) {
            const Point& from = ring[i];
            const Point& to = ring[(i + 1) % ring.size()];
            const double length = std::hypot(to[0] - from[0], to[1] - from[1]);
            if (length <= 0.0) {
                continue;
            }
            const auto vertexAt = [&](const Point& point, float z) {
                return Vertex{.x = static_cast<float>(point[0]),
                              .y = static_cast<float>(point[1]),
                              .z = z,
                              .normalX = static_cast<float>((to[1] - from[1]) / length),
                              .normalY = static_cast<float>((from[0] - to[0]) / length)};
            };
            const Vertex fromBottom = vertexAt(from, -kFoundationDepth);
            const Vertex toBottom = vertexAt(to, -kFoundationDepth);
            const Vertex toTop = vertexAt(to, roofZ);
            const Vertex fromTop = vertexAt(from, roofZ);
            vertices << fromBottom << toBottom << toTop << fromBottom << toTop << fromTop;
        }
    }

    const auto [minX, maxX] = std::ranges::minmax(rings.front(), {}, [](const Point& point) { return point[0]; });
    const auto [minY, maxY] = std::ranges::minmax(rings.front(), {}, [](const Point& point) { return point[1]; });
    const auto groundPoint = [&anchorWorld](double x, double y) { return TileMath::worldToGeo(anchorWorld + QPointF(x, y)); };

    _buildings.append({.groundPoints = {groundPoint(minX[0], minY[1]), groundPoint(maxX[0], minY[1]), groundPoint(maxX[0], maxY[1]), groundPoint(minX[0], maxY[1])},
                       .firstVertex = _vertexData.size() / static_cast<qsizetype>(sizeof(Vertex)),
                       .vertexCount = vertices.size()});
    _vertexData.append(reinterpret_cast<const char*>(vertices.constData()), vertices.size() * static_cast<qsizetype>(sizeof(Vertex)));
}
