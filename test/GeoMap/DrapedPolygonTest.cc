#include "DrapedPolygonTest.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>

#include <QtCore/QCoreApplication>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtPositioning/QGeoCoordinate>
#include <QtTest/QSignalSpy>

#include "DrapedPolygon.h"
#include "DrapedPolygonGeometry.h"
#include "ElevationTilePyramid.h"
#include "FlightPathGeometry.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "HeightField.h"
#include "SurfacePatchModel.h"
#include "TileMath.h"

namespace {

/// A ridge along x = 10: the ground climbs 1 m per meter up to it and falls 2 m per meter past it
double ridgeHeight(const QPointF& point)
{
    return (point.x() <= 10.0) ? point.x() : (10.0 - (2.0 * (point.x() - 10.0)));
}

/// The ridge over [0, 20] x [0, 10] as two squares of two triangles each
QList<PatchMesh::Triangle> ridgeSurface()
{
    QList<PatchMesh::Triangle> surface;
    for (const double west : {0.0, 10.0}) {
        const QPointF southWest(west, 0.0);
        const QPointF southEast(west + 10.0, 0.0);
        const QPointF northWest(west, 10.0);
        const QPointF northEast(west + 10.0, 10.0);
        surface.append(PatchMesh::Triangle{{northWest, southWest, northEast},
                                           {ridgeHeight(northWest), ridgeHeight(southWest), ridgeHeight(northEast)}});
        surface.append(PatchMesh::Triangle{{southEast, northEast, southWest},
                                           {ridgeHeight(southEast), ridgeHeight(northEast), ridgeHeight(southWest)}});
    }
    return surface;
}

double triangleArea(const DrapedPolygon::Vertex& a, const DrapedPolygon::Vertex& b, const DrapedPolygon::Vertex& c)
{
    return qAbs(((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x))) / 2;
}

}  // namespace

void DrapedPolygonTest::_areaIsThePolygonOnTheSurface_data()
{
    QTest::addColumn<QList<QPointF>>("ring");
    QTest::addColumn<double>("expectedArea");
    QTest::addColumn<QList<QList<QPointF>>>("holes");

    const QList<QList<QPointF>> kNoHoles;

    QTest::newRow("over the ridge") << QList<QPointF>{{5, 2}, {15, 2}, {15, 8}, {5, 8}} << 60.0 << kNoHoles;
    QTest::newRow("clockwise") << QList<QPointF>{{5, 8}, {15, 8}, {15, 2}, {5, 2}} << 60.0 << kNoHoles;
    QTest::newRow("concave") << QList<QPointF>{{2, 2}, {18, 2}, {18, 8}, {12, 8}, {12, 5}, {8, 5}, {8, 8}, {2, 8}}
                             << 84.0 << kNoHoles;
    // As a split handle leaves it: a vertex on the line between its neighbors
    QTest::newRow("vertex on an edge") << QList<QPointF>{{5, 2}, {10, 2}, {15, 2}, {15, 8}, {5, 8}} << 60.0 << kNoHoles;
    // PR 15537 review: a double click while tracing, and a ring a file closes itself
    QTest::newRow("vertex twice in a row")
        << QList<QPointF>{{5, 2}, {15, 2}, {15, 2}, {15, 8}, {5, 8}} << 60.0 << kNoHoles;
    QTest::newRow("closed on its first vertex")
        << QList<QPointF>{{5, 2}, {15, 2}, {15, 8}, {5, 8}, {5, 2}} << 60.0 << kNoHoles;
    // Surface triangles away from the polygon's edges are taken whole
    QTest::newRow("around the surface") << QList<QPointF>{{-5, -5}, {25, -5}, {25, 15}, {-5, 15}} << 200.0 << kNoHoles;
    QTest::newRow("beside the surface") << QList<QPointF>{{30, 0}, {40, 0}, {40, 10}, {30, 10}} << 0.0 << kNoHoles;
    QTest::newRow("reaching past the surface")
        << QList<QPointF>{{15, 2}, {25, 2}, {25, 8}, {15, 8}} << 30.0 << kNoHoles;
    // Many vertices, as a loaded file has: a regular polygon and a star, whose areas are known
    const auto radial = [](int count, double evenRadius, double oddRadius) {
        QList<QPointF> ring;
        for (int i = 0; i < count; i++) {
            const double angle = (2.0 * M_PI * i) / count;
            const double radius = (i % 2) ? oddRadius : evenRadius;
            ring.append(QPointF(10.0 + (radius * std::cos(angle)), 5.0 + (radius * std::sin(angle))));
        }
        return ring;
    };
    QTest::newRow("200 vertices") << radial(200, 4.0, 4.0) << (100.0 * 16.0 * std::sin(2.0 * M_PI / 200)) << kNoHoles;
    QTest::newRow("concave with 200 vertices")
        << radial(200, 4.0, 2.0) << (100.0 * 8.0 * std::sin(2.0 * M_PI / 200)) << kNoHoles;
    // A bow tie, as a vertex dragged across an edge leaves it: it has no area that is in or out of it everywhere
    QTest::newRow("self-crossing") << QList<QPointF>{{2, 2}, {18, 8}, {18, 2}, {2, 8}} << 0.0 << kNoHoles;
    // Two far apart vertices changing places: the crossing edges reach across most of the ring
    QList<QPointF> crossed = radial(200, 4.0, 4.0);
    crossed.swapItemsAt(10, 110);
    QTest::newRow("self-crossing with 200 vertices") << crossed << 0.0 << kNoHoles;
    QTest::newRow("too few vertices") << QList<QPointF>{{5, 2}, {15, 2}} << 0.0 << kNoHoles;
    // PR 15541 review: a corridor that closes on itself has an area with a hole
    const QList<QPointF> outer = {{2, 2}, {18, 2}, {18, 8}, {2, 8}};
    QTest::newRow("hole over the ridge") << outer << 88.0 << QList<QList<QPointF>>{{{8, 4}, {12, 4}, {12, 6}, {8, 6}}};
    QTest::newRow("hole in the other winding, closed on its first vertex")
        << outer << 88.0 << QList<QList<QPointF>>{{{8, 4}, {8, 6}, {12, 6}, {12, 4}, {8, 4}}};
    QTest::newRow("two holes") << outer << 84.0
                               << QList<QList<QPointF>>{{{4, 4}, {6, 4}, {6, 6}, {4, 6}},
                                                        {{11, 3}, {15, 3}, {15, 5}, {11, 5}}};
    QTest::newRow("hole with too few vertices") << outer << 96.0 << QList<QList<QPointF>>{{{8, 4}, {12, 4}}};
    // As a self-crossing ring: no area that is in or out of it everywhere
    QTest::newRow("hole across the ring")
        << outer << 0.0 << QList<QList<QPointF>>{{{16, 4}, {20, 4}, {20, 6}, {16, 6}}};
}

void DrapedPolygonTest::_areaIsThePolygonOnTheSurface()
{
    QFETCH(QList<QPointF>, ring);
    QFETCH(double, expectedArea);
    QFETCH(QList<QList<QPointF>>, holes);

    const QList<DrapedPolygon::Vertex> vertices =
        DrapedPolygon::Shape(ring, true /* closed */, holes).drape(ridgeSurface()).area;
    QCOMPARE(vertices.count() % 3, 0);
    double area = 0.0;
    for (qsizetype i = 0; i < vertices.count(); i += 3) {
        area += triangleArea(vertices[i], vertices[i + 1], vertices[i + 2]);
    }
    QVERIFY2(qAbs(area - expectedArea) < 1e-9, qPrintable(QStringLiteral("area %1").arg(area)));
    for (const DrapedPolygon::Vertex& vertex : vertices) {
        QVERIFY2(qAbs(vertex.z - ridgeHeight(QPointF(vertex.x, vertex.y))) < 1e-9,
                 qPrintable(QStringLiteral("(%1, %2) at %3 m").arg(vertex.x).arg(vertex.y).arg(vertex.z)));
    }
}

void DrapedPolygonTest::_openPathIsItsLineOnTheSurface_data()
{
    QTest::addColumn<QList<QPointF>>("path");
    QTest::addColumn<bool>("endsOnSurface");

    // A corridor centerline: two vertices are enough for an open path
    QTest::newRow("across the ridge") << QList<QPointF>{{5, 5}, {13, 5}} << true;
    QTest::newRow("several vertices") << QList<QPointF>{{5, 2}, {15, 2}, {13, 8}} << true;
    // A corridor boundary ring comes closed: an open path keeps a last vertex that repeats the first
    QTest::newRow("ends where it starts") << QList<QPointF>{{5, 2}, {15, 2}, {15, 8}, {5, 8}, {5, 2}} << true;
    QTest::newRow("ends beyond the surface") << QList<QPointF>{{5, 5}, {25, 5}} << false;
}

void DrapedPolygonTest::_openPathIsItsLineOnTheSurface()
{
    QFETCH(QList<QPointF>, path);
    QFETCH(bool, endsOnSurface);

    const DrapedPolygon::Shape shape(path, false /* closed */);
    QVERIFY(shape.isValid());
    const DrapedPolygon::Piece piece = shape.drape(ridgeSurface());
    QVERIFY2(piece.area.isEmpty(), "An open path has no area");

    // The surface gives the height of every vertex it covers, the last one of the path included (PR 15541 review):
    // only a vertex beyond it takes the height it is given
    constexpr double kHeightBeyondSurface = 42.0;
    std::function<double(const QPointF&)> heightBeyondSurface;
    if (!endsOnSurface) {
        heightBeyondSurface = [](const QPointF&) { return kHeightBeyondSurface; };
    }
    const QList<DrapedPolygon::Vertex> outline = shape.outline({piece.crossings}, heightBeyondSurface);
    QVERIFY(outline.count() > path.count());
    QCOMPARE(outline.first().x, path.first().x());
    QCOMPARE(outline.first().y, path.first().y());
    QCOMPARE(outline.last().x, path.last().x());
    QCOMPARE(outline.last().y, path.last().y());
    bool onTheRidge = false;
    for (const DrapedPolygon::Vertex& vertex : outline) {
        const double expected = (vertex.x > 20.0) ? kHeightBeyondSurface : ridgeHeight(QPointF(vertex.x, vertex.y));
        QVERIFY2(qAbs(vertex.z - expected) < 1e-9,
                 qPrintable(QStringLiteral("(%1, %2) at %3 m").arg(vertex.x).arg(vertex.y).arg(vertex.z)));
        onTheRidge |= qAbs(vertex.x - 10.0) < 1e-9;
    }
    QVERIFY2(onTheRidge, "The line cuts through the ridge instead of climbing it");
    QCOMPARE(outline.last().z, endsOnSurface ? ridgeHeight(path.last()) : kHeightBeyondSurface);
}

void DrapedPolygonTest::_outlineBendsWhereTheSurfaceDoes()
{
    const QList<QPointF> ring = {{5, 2}, {15, 2}, {15, 8}, {5, 8}};
    const DrapedPolygon::Shape shape(ring);
    const QList<DrapedPolygon::Vertex> outline = shape.outline({shape.drape(ridgeSurface()).crossings}, nullptr);

    QVERIFY(outline.count() > (ring.count() + 1));
    QCOMPARE(outline.first().x, outline.last().x);
    QCOMPARE(outline.first().y, outline.last().y);
    bool southEdgeOnTheRidge = false;
    bool northEdgeOnTheRidge = false;
    for (qsizetype i = 0; i < outline.count(); i++) {
        const DrapedPolygon::Vertex& vertex = outline[i];
        QVERIFY2(qAbs(vertex.z - ridgeHeight(QPointF(vertex.x, vertex.y))) < 1e-9,
                 qPrintable(QStringLiteral("(%1, %2) at %3 m").arg(vertex.x).arg(vertex.y).arg(vertex.z)));
        southEdgeOnTheRidge |= (qAbs(vertex.x - 10.0) < 1e-9) && (qAbs(vertex.y - 2.0) < 1e-9);
        northEdgeOnTheRidge |= (qAbs(vertex.x - 10.0) < 1e-9) && (qAbs(vertex.y - 8.0) < 1e-9);
        if (i > 0) {
            // No point twice in a row, where two triangles meet
            QVERIFY(std::hypot(vertex.x - outline[i - 1].x, vertex.y - outline[i - 1].y) > 1e-6);
        }
    }
    QVERIFY2(southEdgeOnTheRidge && northEdgeOnTheRidge, "The outline cuts through the ridge instead of climbing it");

    // The surface a batch at a time gives the same line
    const QList<PatchMesh::Triangle> surface = ridgeSurface();
    const QList<DrapedPolygon::Vertex> joined =
        shape.outline({shape.drape(surface.mid(2)).crossings, shape.drape(surface.mid(0, 2)).crossings}, nullptr);
    QCOMPARE(joined.count(), outline.count());
    for (qsizetype i = 0; i < joined.count(); i++) {
        QCOMPARE(joined[i].x, outline[i].x);
        QCOMPARE(joined[i].y, outline[i].y);
        QCOMPARE(joined[i].z, outline[i].z);
    }
}

void DrapedPolygonTest::_outlineGoesAroundEachHole()
{
    const QList<QPointF> ring = {{2, 2}, {18, 2}, {18, 8}, {2, 8}};
    const QList<QPointF> hole = {{8, 4}, {12, 4}, {12, 6}, {8, 6}};
    const DrapedPolygon::Shape shape(ring, true /* closed */, {hole});
    const QList<DrapedPolygon::Vertex> outline = shape.outline({shape.drape(ridgeSurface()).crossings}, nullptr);

    // Two closed lines: the ring, then the hole
    const auto isBreak = [](const DrapedPolygon::Vertex& vertex) { return vertex.isBreak(); };
    QCOMPARE(std::count_if(outline.cbegin(), outline.cend(), isBreak), 1);
    const qsizetype breakIndex = std::find_if(outline.cbegin(), outline.cend(), isBreak) - outline.cbegin();
    const QList<QList<DrapedPolygon::Vertex>> lines = {outline.mid(0, breakIndex), outline.mid(breakIndex + 1)};
    const QList<QPointF> starts = {ring.first(), hole.first()};
    for (qsizetype i = 0; i < lines.count(); i++) {
        const QList<DrapedPolygon::Vertex>& line = lines[i];
        QVERIFY(line.count() > 5);
        QCOMPARE(QPointF(line.first().x, line.first().y), starts[i]);
        QCOMPARE(QPointF(line.last().x, line.last().y), starts[i]);
        for (const DrapedPolygon::Vertex& vertex : line) {
            QVERIFY2(qAbs(vertex.z - ridgeHeight(QPointF(vertex.x, vertex.y))) < 1e-9,
                     qPrintable(QStringLiteral("(%1, %2) at %3 m").arg(vertex.x).arg(vertex.y).arg(vertex.z)));
        }
    }
}

void DrapedPolygonTest::_outlineSpansGroundWithoutSurface()
{
    // The east half is off the surface: its vertices take the height they are given
    const QList<QPointF> ring = {{15, 2}, {25, 2}, {25, 8}, {15, 8}};
    const DrapedPolygon::Shape shape(ring);
    const QList<DrapedPolygon::Vertex> outline =
        shape.outline({shape.drape(ridgeSurface()).crossings}, [](const QPointF&) { return 42.0; });

    int offSurface = 0;
    for (const DrapedPolygon::Vertex& vertex : outline) {
        if (vertex.x > 20.0) {
            QCOMPARE(vertex.z, 42.0);
            offSurface++;
        } else {
            QVERIFY(qAbs(vertex.z - ridgeHeight(QPointF(vertex.x, vertex.y))) < 1e-9);
        }
    }
    QCOMPARE(offSurface, 2);
    QCOMPARE(outline.first().x, outline.last().x);

    // Only outlined
    QVERIFY(shape.drape(ridgeSurface(), false /* withArea */).area.isEmpty());
}

void DrapedPolygonTest::_geometryDrapesOverTheRenderedSurface_data()
{
    QTest::addColumn<QGeoCoordinate>("center");
    QTest::newRow("inland") << QGeoCoordinate(47.3977419, 8.5455938);
    // The view is on the world's west edge, and the polygon's first vertex across it at the east edge
    QTest::newRow("over the antimeridian") << QGeoCoordinate(-17.7, -180.0);
}

void DrapedPolygonTest::_geometryDrapesOverTheRenderedSurface()
{
    QFETCH(QGeoCoordinate, center);
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(center, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    scene.setTerrainScale(1.0);
    SurfacePatchModel model;
    model.setScene(&scene);
    model.setDebugHills(true);
    model.drainUpdates();

    DrapedPolygonGeometry geometry;
    geometry.setScene(&scene);
    geometry.setSurfaceModel(&model);
    geometry.setCoordinates({QVariant::fromValue(center.atDistanceAndAzimuth(300, 315)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(300, 45)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(300, 135)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(300, 225))});
    // Rebuilds are queued to coalesce burst triggers
    QCoreApplication::processEvents();

    const QGeoCoordinate anchor = geometry.anchorCoordinate();
    QVERIFY(anchor.isValid());
    const QVariantList outline = geometry.outline();
    QVERIFY(outline.count() > 5);
    double lowest = anchor.altitude();
    double highest = anchor.altitude();
    for (const QVariant& variant : outline) {
        const QGeoCoordinate point = variant.value<QGeoCoordinate>();
        QVERIFY(qAbs(point.altitude() - model.terrainHeightAt(point)) < 0.01);
        lowest = qMin(lowest, point.altitude());
        highest = qMax(highest, point.altitude());
    }
    QCOMPARE_GT(highest - lowest, 1.0);

    // Every vertex of the area is on the surface, relative to the anchor
    const QByteArray data = geometry.vertexData();
    const qsizetype vertexCount = data.size() / qsizetype(3 * sizeof(float));
    QVERIFY(vertexCount >= 3);
    QCOMPARE(vertexCount % 3, 0);
    const QPointF anchorWorld = TileMath::geoToWorld(anchor);
    for (qsizetype i = 0; i < vertexCount; i++) {
        float position[3];
        std::memcpy(position, data.constData() + (i * qsizetype(sizeof(position))), sizeof(position));
        // Within the polygon, 300 m from its center
        QCOMPARE_LT(std::hypot(position[0], position[1]), 1000.0f);
        const QGeoCoordinate onGround = TileMath::worldToGeo(anchorWorld + QPointF(position[0], position[1]));
        const double height = anchor.altitude() + (position[2] / scene.verticalScale());
        QVERIFY2(
            qAbs(height - model.terrainHeightAt(onGround)) < 0.05,
            qPrintable(
                QStringLiteral("vertex at %1 m, surface at %2 m").arg(height).arg(model.terrainHeightAt(onGround))));
    }

    // Without an area to fill only the outline is built
    geometry.setFilled(false);
    QCoreApplication::processEvents();
    QCOMPARE(geometry.vertexData().size(), 0);
    QCOMPARE(geometry.outline(), outline);

    // A hole is left out of the area, and outlined after a break
    geometry.setFilled(true);
    QCoreApplication::processEvents();
    const qsizetype filledSize = geometry.vertexData().size();
    // Wrapped by hand: a braced list of one list would copy it instead of nesting it
    const QVariantList hole = {QVariant::fromValue(center.atDistanceAndAzimuth(100, 315)),
                               QVariant::fromValue(center.atDistanceAndAzimuth(100, 45)),
                               QVariant::fromValue(center.atDistanceAndAzimuth(100, 135)),
                               QVariant::fromValue(center.atDistanceAndAzimuth(100, 225))};
    QVariantList holes;
    holes.append(QVariant(hole));
    geometry.setHoles(holes);
    QCoreApplication::processEvents();
    QVERIFY(!geometry.vertexData().isEmpty());
    QVERIFY(geometry.vertexData().size() != filledSize);
    const QVariantList withHole = geometry.outline();
    QCOMPARE(std::count_if(withHole.cbegin(), withHole.cend(),
                           [](const QVariant& point) { return !point.value<QGeoCoordinate>().isValid(); }),
             1);
    geometry.setHoles(QVariantList());

    // An open path drapes from two coordinates on, and its line ends at the last one instead of closing. Due north,
    // as Basic makes the centerline of a corridor: its bounds have no width (PR 15541 review).
    geometry.setClosed(false);
    const QGeoCoordinate south(center.latitude() - 0.003, center.longitude());
    const QGeoCoordinate north(center.latitude() + 0.003, center.longitude());
    geometry.setCoordinates({QVariant::fromValue(south), QVariant::fromValue(north)});
    QCoreApplication::processEvents();
    const QVariantList line = geometry.outline();
    QVERIFY2(line.count() > 2, "A line due north is not laid over the surface between its ends");
    QCOMPARE_LT(line.first().value<QGeoCoordinate>().distanceTo(south), 0.01);
    QCOMPARE_LT(line.last().value<QGeoCoordinate>().distanceTo(north), 0.01);
    for (const QVariant& variant : line) {
        const QGeoCoordinate point = variant.value<QGeoCoordinate>();
        QVERIFY(qAbs(point.altitude() - model.terrainHeightAt(point)) < 0.01);
    }
}

void DrapedPolygonTest::_wideRingDrapesOnTheViewedCopy()
{
    // The offline maps editor outlines a tile set spanning -170 to 170 degrees eastward with
    // midpoints keeping each edge shorter than 180 degrees. With the camera inside the region,
    // the area must drape the surface there: choosing the world copy by the ring's first vertex
    // would put the whole ring a world width east of the camera (PR 15556 review).
    const QGeoCoordinate center(0.0, 20.0);
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(center, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    scene.setTerrainScale(1.0);
    SurfacePatchModel model;
    model.setScene(&scene);
    model.setDebugHills(true);
    model.drainUpdates();

    DrapedPolygonGeometry geometry;
    geometry.setScene(&scene);
    geometry.setSurfaceModel(&model);
    geometry.setCoordinates({QVariant::fromValue(QGeoCoordinate(5, -170)), QVariant::fromValue(QGeoCoordinate(5, 0)),
                             QVariant::fromValue(QGeoCoordinate(5, 170)), QVariant::fromValue(QGeoCoordinate(-5, 170)),
                             QVariant::fromValue(QGeoCoordinate(-5, 0)),
                             QVariant::fromValue(QGeoCoordinate(-5, -170))});
    QCoreApplication::processEvents();

    // The surface around the camera is inside the ring, so the area is drawn there
    const QByteArray data = geometry.vertexData();
    const qsizetype vertexCount = data.size() / qsizetype(3 * sizeof(float));
    QVERIFY2(vertexCount >= 3, "no area draped over the surface inside the ring");
    // GeoMapItem places the node by unwrapping the anchor on its own: composed with the vertex
    // offsets, every vertex must stay on the primary world copy the camera views, never a world
    // width east or west of it
    const QPointF placed = scene.worldFor(geometry.anchorCoordinate());
    const double eastEdge = TileMath::geoToWorld(QGeoCoordinate(0, 180.0 - 1e-9)).x();
    for (qsizetype i = 0; i < vertexCount; i++) {
        float position[3];
        std::memcpy(position, data.constData() + (i * qsizetype(sizeof(position))), sizeof(position));
        QCOMPARE_LE(placed.x() + position[0], eastEdge);
        QCOMPARE_GE(placed.x() + position[0], -eastEdge);
    }

    // The outline model shares the anchor through anchorOverride (GeoMapDrapedArea): placed by the
    // same node, its vertices stay on that copy too
    FlightPathGeometry outlineGeometry;
    outlineGeometry.setScene(&scene);
    outlineGeometry.setAnchorOverride(geometry.anchorCoordinate());
    outlineGeometry.setPath(geometry.outline());
    const QByteArray outlineData = outlineGeometry.vertexData();
    const qsizetype vertexSize = FlightPathGeometry::kFloatsPerVertex * qsizetype(sizeof(float));
    QVERIFY(outlineData.size() >= 2 * vertexSize);
    for (qsizetype offset = 0; offset < outlineData.size(); offset += vertexSize) {
        float x;
        std::memcpy(&x, outlineData.constData() + offset, sizeof(x));
        QCOMPARE_LE(placed.x() + x, eastEdge);
        QCOMPARE_GE(placed.x() + x, -eastEdge);
    }
}

void DrapedPolygonTest::_fullWorldOutlineStaysOnTheViewedCopy()
{
    // A full-world ring anchors at its longitude midpoint, so its seam vertex is exactly half a
    // world from the anchor, and the sign of its wrapped longitude follows the viewed copy: +180
    // once the camera has panned east across the antimeridian. Re-unwrapping that longitude is
    // ambiguous and lands the outline a world east of the fill; the producer's exact offset must
    // carry it instead (PR 15556 review).
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(QGeoCoordinate(0.0, 170.0), 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    scene.setTerrainScale(1.0);
    // Panning on east across the antimeridian: the center world x grows past half a world and the
    // scene origin re-anchors beyond it
    camera.setCenter(QGeoCoordinate(0.0, -150.0));
    SurfacePatchModel model;
    model.setScene(&scene);
    model.setDebugHills(true);
    model.drainUpdates();

    DrapedPolygonGeometry geometry;
    geometry.setScene(&scene);
    geometry.setSurfaceModel(&model);
    geometry.setCoordinates({QVariant::fromValue(QGeoCoordinate(5, -180)), QVariant::fromValue(QGeoCoordinate(5, -60)),
                             QVariant::fromValue(QGeoCoordinate(5, 60)), QVariant::fromValue(QGeoCoordinate(5, 180)),
                             QVariant::fromValue(QGeoCoordinate(-5, 180)), QVariant::fromValue(QGeoCoordinate(-5, 60)),
                             QVariant::fromValue(QGeoCoordinate(-5, -60)),
                             QVariant::fromValue(QGeoCoordinate(-5, -180))});
    QCoreApplication::processEvents();

    const qsizetype vertexCount = geometry.vertexData().size() / qsizetype(3 * sizeof(float));
    QVERIFY2(vertexCount >= 3, "no area draped over the surface inside the ring");

    // Composed as GeoMapDrapedArea does, the outline circles the copy the camera views: the
    // camera's own meridian is within its extent, not a world west of it
    const QPointF placed = scene.worldFor(geometry.anchorCoordinate());
    FlightPathGeometry outlineGeometry;
    outlineGeometry.setScene(&scene);
    outlineGeometry.setAnchorOverride(geometry.anchorCoordinate());
    outlineGeometry.setStartWorldXOffset(geometry.outlineStartOffsetX());
    outlineGeometry.setPath(geometry.outline());
    const QByteArray outlineData = outlineGeometry.vertexData();
    const qsizetype vertexSize = FlightPathGeometry::kFloatsPerVertex * qsizetype(sizeof(float));
    QVERIFY(outlineData.size() >= 2 * vertexSize);
    double minX = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    for (qsizetype offset = 0; offset < outlineData.size(); offset += vertexSize) {
        float x;
        std::memcpy(&x, outlineData.constData() + offset, sizeof(x));
        minX = qMin(minX, placed.x() + x);
        maxX = qMax(maxX, placed.x() + x);
    }
    QCOMPARE_LE(minX, scene.sceneOrigin().x());
    QCOMPARE_GE(maxX, scene.sceneOrigin().x());
}

void DrapedPolygonTest::_geometryRebuildsOnlyWhenItsSurfaceChanges()
{
    const QGeoCoordinate center(47.3977419, 8.5455938);
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(center, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    scene.setTerrainScale(1.0);
    SurfacePatchModel model;
    model.setScene(&scene);
    model.drainUpdates();

    DrapedPolygonGeometry geometry;
    geometry.setScene(&scene);
    geometry.setSurfaceModel(&model);
    geometry.setCoordinates({QVariant::fromValue(center.atDistanceAndAzimuth(100, 315)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(100, 45)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(100, 135)),
                             QVariant::fromValue(center.atDistanceAndAzimuth(100, 225))});
    QCoreApplication::processEvents();
    // Holds the buffer, so that a rebuild cannot get the same one again
    const QByteArray built = geometry.vertexData();
    QVERIFY(!built.isEmpty());
    QSignalSpy outlineSpy(&geometry, &DrapedPolygonGeometry::outlineChanged);

    // The surface changes somewhere else, as it does all the time while the camera moves
    const TileMath::TileKey elsewhere =
        TileMath::tileForWorld(TileMath::geoToWorld(center.atDistanceAndAzimuth(50000, 90)), 12);
    ElevationTilePyramid::Grid grid;
    grid.width = 4;
    grid.height = 4;
    grid.heights = QList<float>(16, 500.0f);
    QSignalSpy heightsSpy(&model, &SurfacePatchModel::terrainHeightsChanged);
    QVERIFY(model.heightField()->insertTile(elsewhere, grid));
    QCOMPARE_GT(heightsSpy.count(), 0);
    QCoreApplication::processEvents();
    QVERIFY(geometry.vertexData().constData() == built.constData());
    QCOMPARE(outlineSpy.count(), 0);

    // Under the polygon
    QVERIFY(model.heightField()->insertTile(TileMath::tileForWorld(TileMath::geoToWorld(center), 12), grid));
    QCoreApplication::processEvents();
    QVERIFY(geometry.vertexData().constData() != built.constData());
    QCOMPARE(outlineSpy.count(), 1);
    QCOMPARE_GT(geometry.outline().first().value<QGeoCoordinate>().altitude(), 400.0);
    // The anchor stays put, so that the pieces of the patches that did not change still fit
    QCOMPARE(geometry.anchorCoordinate().altitude(), 0.0);
}

void DrapedPolygonTest::_outlineFollowsTheTerrainBeyondTheSurface()
{
    const QGeoCoordinate center(47.3977419, 8.5455938);
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(center, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    scene.setTerrainScale(1.0);
    SurfacePatchModel model;
    model.setScene(&scene);
    model.drainUpdates();

    // Reaches far past the surface that is drawn
    const QGeoCoordinate beyond = center.atDistanceAndAzimuth(200000, 90);
    QVERIFY(model.renderedPatches(QRectF(TileMath::geoToWorld(beyond) - QPointF(1, 1), QSizeF(2, 2))).isEmpty());
    DrapedPolygonGeometry geometry;
    geometry.setScene(&scene);
    geometry.setSurfaceModel(&model);
    geometry.setCoordinates({QVariant::fromValue(center.atDistanceAndAzimuth(100, 315)), QVariant::fromValue(beyond),
                             QVariant::fromValue(center.atDistanceAndAzimuth(100, 225))});
    QCoreApplication::processEvents();
    const QByteArray built = geometry.vertexData();
    QVERIFY(!built.isEmpty());
    const auto altitudeBeyond = [&] {
        const QVariantList outline = geometry.outline();
        for (const QVariant& variant : outline) {
            const QGeoCoordinate point = variant.value<QGeoCoordinate>();
            if (point.distanceTo(beyond) < 1.0) {
                return point.altitude();
            }
        }
        return qQNaN();
    };
    QCOMPARE(altitudeBeyond(), 0.0);

    // Terrain data arrives there, which changes nothing that is drawn (PR 15537 review)
    ElevationTilePyramid::Grid grid;
    grid.width = 4;
    grid.height = 4;
    grid.heights = QList<float>(16, 500.0f);
    QVERIFY(model.heightField()->insertTile(TileMath::tileForWorld(TileMath::geoToWorld(beyond), 12), grid));
    QCoreApplication::processEvents();
    QCOMPARE_GT(altitudeBeyond(), 400.0);
    // The area on the surface is kept
    QVERIFY(geometry.vertexData().constData() == built.constData());
}

UT_REGISTER_TEST_LIGHTWEIGHT(DrapedPolygonTest, TestLabel::Unit)
