#include "FlightPathGeometryTest.h"

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QVariant>
#include <QtGui/QVector3D>
#include <QtPositioning/QGeoCoordinate>

#include <array>
#include <cmath>
#include <cstring>

#include "FlightPathGeometry.h"
#include "GeoScene.h"
#include "TileMath.h"

namespace {

// Float offsets within a vertex: position 3, incoming direction 3, outgoing direction 3, side flag, highlight flag
constexpr int kIncomingOffset = 3;
constexpr int kOutgoingOffset = 6;
constexpr int kSideOffset = 9;
constexpr int kHighlightOffset = 10;

// Near-equator coordinates: unanchored GeoScene has verticalScale == 1, so z
// offsets equal altitude differences exactly
const QGeoCoordinate kStart(0.001, 0.001, 100.0);

std::array<float, FlightPathGeometry::kFloatsPerVertex> vertexAt(const QByteArray& data, int index)
{
    std::array<float, FlightPathGeometry::kFloatsPerVertex> vertex{};
    std::memcpy(vertex.data(), data.constData() + (static_cast<qsizetype>(index) * sizeof(vertex)), sizeof(vertex));
    return vertex;
}

QVariantList makePath(const QList<QGeoCoordinate>& coordinates)
{
    QVariantList path;
    for (const QGeoCoordinate& coordinate : coordinates) {
        path.append(QVariant::fromValue(coordinate));
    }
    return path;
}

}  // namespace

void FlightPathGeometryTest::_emptyAndShortPaths()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    QCOMPARE(geometry.vertexData().size(), 0);
    QCOMPARE(geometry.pointCount(), 0);
    QVERIFY(!geometry.anchorCoordinate().isValid());

    // A single point has no ribbon yet but anchors the item
    geometry.setPath(makePath({kStart}));
    QCOMPARE(geometry.vertexData().size(), 0);
    QCOMPARE(geometry.pointCount(), 1);
    QCOMPARE(geometry.anchorCoordinate(), kStart);

    // Invalid coordinates are dropped
    geometry.setPath(makePath({kStart, QGeoCoordinate()}));
    QCOMPARE(geometry.pointCount(), 1);
    QCOMPARE(geometry.vertexData().size(), 0);

    // No scene: no geometry even with enough points
    FlightPathGeometry sceneless;
    sceneless.setPath(makePath({kStart, kStart.atDistanceAndAzimuth(100, 90)}));
    QCOMPARE(sceneless.pointCount(), 2);
    QCOMPARE(sceneless.vertexData().size(), 0);
}

void FlightPathGeometryTest::_ribbonLayout()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    const QGeoCoordinate second = kStart.atDistanceAndAzimuth(100, 90);
    QGeoCoordinate third = second.atDistanceAndAzimuth(100, 90);
    third.setAltitude(kStart.altitude() + 25.0);
    geometry.setPath(makePath({kStart, second, third}));

    QCOMPARE(geometry.primitiveType(), QQuick3DGeometry::PrimitiveType::TriangleStrip);
    QCOMPARE(geometry.stride(), FlightPathGeometry::kFloatsPerVertex * static_cast<int>(sizeof(float)));
    QCOMPARE(geometry.vertexData().size(),
             3 * 2 * FlightPathGeometry::kFloatsPerVertex * static_cast<int>(sizeof(float)));
    QCOMPARE(geometry.attributeCount(), 4);

    const QQuick3DGeometry::Attribute position = geometry.attribute(0);
    QCOMPARE(position.semantic, QQuick3DGeometry::Attribute::PositionSemantic);
    QCOMPARE(position.offset, 0);
    QCOMPARE(position.componentType, QQuick3DGeometry::Attribute::F32Type);

    const QQuick3DGeometry::Attribute incoming = geometry.attribute(1);
    QCOMPARE(incoming.semantic, QQuick3DGeometry::Attribute::NormalSemantic);
    QCOMPARE(incoming.offset, kIncomingOffset * static_cast<int>(sizeof(float)));
    QCOMPARE(incoming.componentType, QQuick3DGeometry::Attribute::F32Type);

    const QQuick3DGeometry::Attribute outgoing = geometry.attribute(2);
    QCOMPARE(outgoing.semantic, QQuick3DGeometry::Attribute::TangentSemantic);
    QCOMPARE(outgoing.offset, kOutgoingOffset * static_cast<int>(sizeof(float)));
    QCOMPARE(outgoing.componentType, QQuick3DGeometry::Attribute::F32Type);

    const QQuick3DGeometry::Attribute side = geometry.attribute(3);
    QCOMPARE(side.semantic, QQuick3DGeometry::Attribute::TexCoord0Semantic);
    QCOMPARE(side.offset, kSideOffset * static_cast<int>(sizeof(float)));
    QCOMPARE(side.componentType, QQuick3DGeometry::Attribute::F32Type);

    const QByteArray data = geometry.vertexData();

    // Anchor-relative: the first pair sits at the origin
    QCOMPARE(vertexAt(data, 0)[0], 0.0f);
    QCOMPARE(vertexAt(data, 0)[1], 0.0f);
    QCOMPARE(vertexAt(data, 0)[2], 0.0f);

    // Both vertices of a pair share the centerline position
    for (int point = 0; point < 3; point++) {
        const auto left = vertexAt(data, point * 2);
        const auto right = vertexAt(data, (point * 2) + 1);
        for (int component = 0; component < kSideOffset; component++) {
            QCOMPARE(left[component], right[component]);
        }
    }

    // z offsets are altitude differences (verticalScale == 1 near the equator)
    QCOMPARE(vertexAt(data, 2)[2], 0.0f);
    QCOMPARE(vertexAt(data, 4)[2], 25.0f);
    QCOMPARE(geometry.boundsMax().z(), 25.0f);
    QCOMPARE(geometry.boundsMin().z(), 0.0f);

    // Horizontal positions match the double-precision mercator offsets
    const QPointF expected = TileMath::geoToWorld(second) - TileMath::geoToWorld(kStart);
    QCOMPARE_LT(std::abs(vertexAt(data, 2)[0] - expected.x()), 1e-3);
    QCOMPARE_LT(std::abs(vertexAt(data, 2)[1] - expected.y()), 1e-3);

    // Over the antimeridian the path carries on across it: about 111 m east, not around the world west
    geometry.setPath(makePath({QGeoCoordinate(0.0, 179.9995, 10.0), QGeoCoordinate(0.0, -179.9995, 10.0)}));
    QCOMPARE_LT(std::abs(vertexAt(geometry.vertexData(), 2)[0] - 111.3f), 1.0f);

    // Past halfway around the world from its start the path carries on from its last point: a leg of 0.02 degrees
    // is about 2.2 km, not around the world
    geometry.setPath(makePath({QGeoCoordinate(0.0, 179.0, 10.0), QGeoCoordinate(0.0, 90.0, 10.0),
                               QGeoCoordinate(0.0, -1.01, 10.0), QGeoCoordinate(0.0, -0.99, 10.0)}));
    const QByteArray longPath = geometry.vertexData();
    QCOMPARE_LT(std::abs((vertexAt(longPath, 6)[0] - vertexAt(longPath, 4)[0]) - 2226.4f), 10.0f);
}

void FlightPathGeometryTest::_directionsAndSides()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    // A bend: east then north
    const QGeoCoordinate corner = kStart.atDistanceAndAzimuth(100, 90);
    geometry.setPath(makePath({kStart, corner, corner.atDistanceAndAzimuth(100, 0)}));
    const QByteArray data = geometry.vertexData();

    for (int point = 0; point < 3; point++) {
        const auto vertex = vertexAt(data, point * 2);
        for (const int offset : {kIncomingOffset, kOutgoingOffset}) {
            const QVector3D direction(vertex[offset], vertex[offset + 1], vertex[offset + 2]);
            QCOMPARE_LT(std::abs(direction.length() - 1.0f), 1e-5f);
        }

        // Side flags alternate -1 / +1 within each pair
        QCOMPARE(vertexAt(data, point * 2)[kSideOffset], -1.0f);
        QCOMPARE(vertexAt(data, (point * 2) + 1)[kSideOffset], 1.0f);
    }

    // A point carries the directions of the segments into and out of it, which the shader joins as they are seen.
    // An end of the path has one segment, which stands for both.
    const auto segmentDirection = [&data](int fromPoint, int toPoint) {
        const auto from = vertexAt(data, fromPoint * 2);
        const auto to = vertexAt(data, toPoint * 2);
        return QVector3D(to[0] - from[0], to[1] - from[1], to[2] - from[2]).normalized();
    };
    const auto directionAt = [&data](int point, int offset) {
        const auto vertex = vertexAt(data, point * 2);
        return QVector3D(vertex[offset], vertex[offset + 1], vertex[offset + 2]);
    };
    QCOMPARE_LT((directionAt(0, kIncomingOffset) - segmentDirection(0, 1)).length(), 1e-5f);
    QCOMPARE_LT((directionAt(0, kOutgoingOffset) - segmentDirection(0, 1)).length(), 1e-5f);
    QCOMPARE_LT((directionAt(1, kIncomingOffset) - segmentDirection(0, 1)).length(), 1e-5f);
    QCOMPARE_LT((directionAt(1, kOutgoingOffset) - segmentDirection(1, 2)).length(), 1e-5f);
    QCOMPARE_LT((directionAt(2, kIncomingOffset) - segmentDirection(1, 2)).length(), 1e-5f);
    QCOMPARE_LT((directionAt(2, kOutgoingOffset) - segmentDirection(1, 2)).length(), 1e-5f);

    // Straight vertical climb keeps a valid vertical tangent (a horizontal
    // perpendicular here rendered the ribbon edge-on and invisible)
    QGeoCoordinate above = kStart;
    above.setAltitude(kStart.altitude() + 50.0);
    geometry.setPath(makePath({kStart, above}));
    const QByteArray vertical = geometry.vertexData();
    const auto climb = vertexAt(vertical, 0);
    QCOMPARE(climb[kIncomingOffset], 0.0f);
    QCOMPARE(climb[kIncomingOffset + 1], 0.0f);
    QCOMPARE(climb[kIncomingOffset + 2], 1.0f);
}

void FlightPathGeometryTest::_highlightFlags()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    const auto highlightsOf = [&geometry] {
        QList<float> highlights;
        for (int point = 0; point < geometry.pointCount(); point++) {
            const float left = vertexAt(geometry.vertexData(), point * 2)[kHighlightOffset];
            const float right = vertexAt(geometry.vertexData(), (point * 2) + 1)[kHighlightOffset];
            if (left != right) {
                return QList<float>();
            }
            highlights.append(left);
        }
        return highlights;
    };

    const QGeoCoordinate second = kStart.atDistanceAndAzimuth(100, 90);
    const QGeoCoordinate third = second.atDistanceAndAzimuth(100, 90);

    // No flags: nothing highlighted
    geometry.setPath(makePath({kStart, second, third}));
    QCOMPARE(highlightsOf(), QList<float>({0.0f, 0.0f, 0.0f}));

    // Each point's flag reaches both of its vertices; a dropped invalid
    // coordinate takes its flag with it
    geometry.setPath(makePath({QGeoCoordinate(), kStart, second, third}), QVariantList{true, false, true, false});
    QCOMPARE(highlightsOf(), QList<float>({0.0f, 1.0f, 0.0f}));

    // Missing trailing flags and appended points are unhighlighted
    geometry.setPath(makePath({kStart, second}), QVariantList{true});
    geometry.appendPoint(third);
    QCOMPARE(highlightsOf(), QList<float>({1.0f, 0.0f, 0.0f}));
}

void FlightPathGeometryTest::_invalidCoordinateBreaksTheRibbon()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    // East to a complex item's entry, then north from its exit
    const QGeoCoordinate entry = kStart.atDistanceAndAzimuth(100, 90);
    const QGeoCoordinate exit = entry.atDistanceAndAzimuth(200, 135);
    const QGeoCoordinate end = exit.atDistanceAndAzimuth(100, 0);
    geometry.setPath(makePath({kStart, entry, QGeoCoordinate(), exit, end}), {false, false, false, true, true});
    QCOMPARE(geometry.pointCount(), 4);

    // The strip gets from one line to the next through a pair without width at the end of the first line and one
    // at the start of the second, which leaves no area between the lines
    const QByteArray data = geometry.vertexData();
    const int pairCount = static_cast<int>(data.size() / (2 * sizeof(float) * FlightPathGeometry::kFloatsPerVertex));
    QCOMPARE(pairCount, 6);
    const auto position = [&](int pair) {
        const auto vertex = vertexAt(data, pair * 2);
        return QVector3D(vertex[0], vertex[1], vertex[2]);
    };
    const auto tangent = [&](int pair) {
        const auto vertex = vertexAt(data, pair * 2);
        return QVector3D(vertex[kIncomingOffset], vertex[kIncomingOffset + 1], vertex[kIncomingOffset + 2]);
    };
    for (int pair = 0; pair < pairCount; pair++) {
        const bool hasWidth = (pair != 2) && (pair != 3);
        QCOMPARE(vertexAt(data, pair * 2)[kSideOffset], hasWidth ? -1.0f : 0.0f);
        QCOMPARE(vertexAt(data, (pair * 2) + 1)[kSideOffset], hasWidth ? 1.0f : 0.0f);
    }
    QCOMPARE(position(2), position(1));
    QCOMPARE(position(3), position(4));

    // Each line ends squarely: the direction across the break does not turn the ends towards each other
    QCOMPARE_GT(tangent(1).x(), 0.999f);
    QCOMPARE_GT(tangent(4).y(), 0.999f);

    // The highlight of a point is the one given at its place in the path, the break included
    QCOMPARE(vertexAt(data, 2)[kHighlightOffset], 0.0f);
    QCOMPARE(vertexAt(data, 8)[kHighlightOffset], 1.0f);

    // A break that no line follows, or that none comes before, is nothing to draw
    geometry.setPath(makePath({QGeoCoordinate(), kStart, entry, QGeoCoordinate()}));
    QCOMPARE(geometry.pointCount(), 2);
    QCOMPARE(geometry.vertexData().size(),
             2 * 2 * FlightPathGeometry::kFloatsPerVertex * static_cast<int>(sizeof(float)));
}

void FlightPathGeometryTest::_pathMutations()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    geometry.appendPoint(kStart);
    QCOMPARE(geometry.anchorCoordinate(), kStart);
    QCOMPARE(geometry.vertexData().size(), 0);

    geometry.appendPoint(kStart.atDistanceAndAzimuth(100, 90));
    QCOMPARE(geometry.pointCount(), 2);
    QCOMPARE(geometry.vertexData().size(),
             2 * 2 * FlightPathGeometry::kFloatsPerVertex * static_cast<int>(sizeof(float)));

    // Colinear updates rewrite the last pair in place
    QGeoCoordinate moved = kStart.atDistanceAndAzimuth(200, 90);
    moved.setAltitude(kStart.altitude() + 10.0);
    geometry.updateLastPoint(moved);
    QCOMPARE(geometry.pointCount(), 2);
    QCOMPARE(vertexAt(geometry.vertexData(), 2)[2], 10.0f);

    // Invalid input is ignored
    geometry.appendPoint(QGeoCoordinate());
    geometry.updateLastPoint(QGeoCoordinate());
    QCOMPARE(geometry.pointCount(), 2);

    geometry.clearPath();
    QCOMPARE(geometry.pointCount(), 0);
    QCOMPARE(geometry.vertexData().size(), 0);
    QVERIFY(!geometry.anchorCoordinate().isValid());
}

void FlightPathGeometryTest::_incrementalMatchesRebuild()
{
    GeoScene scene;
    FlightPathGeometry incremental;
    incremental.setScene(&scene);

    // Mirror every mutation into a coordinate list for the reference rebuild
    QList<QGeoCoordinate> coordinates;
    const auto append = [&](const QGeoCoordinate& coordinate) {
        coordinates.append(coordinate);
        incremental.appendPoint(coordinate);
    };
    const auto updateLast = [&](const QGeoCoordinate& coordinate) {
        coordinates.last() = coordinate;
        incremental.updateLastPoint(coordinate);
    };

    append(kStart);
    append(kStart.atDistanceAndAzimuth(100, 90));
    updateLast(kStart.atDistanceAndAzimuth(150, 90));  // colinear extension
    QGeoCoordinate climb = coordinates.last();
    climb.setAltitude(kStart.altitude() + 40.0);
    append(climb);                              // straight vertical climb
    append(climb);                              // repeated point: degenerate segment
    append(climb.atDistanceAndAzimuth(80, 0));  // bend north
    QGeoCoordinate lowered = coordinates.last();
    lowered.setAltitude(kStart.altitude() + 20.0);
    updateLast(lowered);  // re-tilts the last segment and its neighbor's blend
    // On past halfway around the world from the start, where the last leg of 0.04 degrees is about 4.5 km
    append(QGeoCoordinate(0.001, 90.0, lowered.altitude()));
    append(QGeoCoordinate(0.001, 179.99, lowered.altitude()));
    append(QGeoCoordinate(0.001, -179.98, lowered.altitude()));
    updateLast(QGeoCoordinate(0.001, -179.97, lowered.altitude()));
    const QByteArray appended = incremental.vertexData();
    const int lastPoint = incremental.pointCount() - 1;
    QCOMPARE_LT(std::abs((vertexAt(appended, lastPoint * 2)[0] - vertexAt(appended, (lastPoint - 1) * 2)[0]) - 4452.8f),
                10.0f);

    FlightPathGeometry reference;
    reference.setScene(&scene);
    reference.setPath(makePath(coordinates));

    QCOMPARE(incremental.pointCount(), reference.pointCount());
    QCOMPARE(incremental.vertexData(), reference.vertexData());
    QCOMPARE(incremental.boundsMin(), reference.boundsMin());
    QCOMPARE(incremental.boundsMax(), reference.boundsMax());
}

void FlightPathGeometryTest::_anchorOverrideAnchorsOffsets()
{
    GeoScene scene;
    FlightPathGeometry geometry;
    geometry.setScene(&scene);

    // A ribbon under another item (GeoMapDrapedArea's outline) shares its anchor: offsets are
    // relative to the override, and the first point takes the world copy nearest to it, which for
    // a point past halfway around the world is not its canonical one (PR 15556 review)
    const QGeoCoordinate anchor(0.0, 20.0, 50.0);
    const QGeoCoordinate start(0.0, -170.0, 60.0);
    geometry.setAnchorOverride(anchor);
    geometry.setPath(makePath({start, QGeoCoordinate(0.01, -170.0, 60.0)}));
    QCOMPARE(geometry.anchorCoordinate(), anchor);

    const auto first = vertexAt(geometry.vertexData(), 0);
    const double anchorX = TileMath::geoToWorld(anchor).x();
    const double expectedX = TileMath::unwrapWorldX(TileMath::geoToWorld(start).x(), anchorX) - anchorX;
    QCOMPARE_GT(expectedX, 0.0);  // east of the anchor on its nearest copy, not a world west
    QCOMPARE_LT(std::abs(first[0] - static_cast<float>(expectedX)), 10.0f);
    QCOMPARE(first[2], 10.0f);    // z offsets relative to the override's altitude

    // Clearing the override re-anchors at the first point
    geometry.setAnchorOverride(QGeoCoordinate());
    QCOMPARE(geometry.anchorCoordinate(), start);
    QCOMPARE(vertexAt(geometry.vertexData(), 0)[0], 0.0f);
    QCOMPARE(vertexAt(geometry.vertexData(), 0)[2], 0.0f);
}

UT_REGISTER_TEST_LIGHTWEIGHT(FlightPathGeometryTest, TestLabel::Unit)
