#include "BuildingGeometryTest.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QtGui/QVector3D>

#include "BuildingGeometry.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "HeightField.h"
#include "SurfacePatchModel.h"
#include "TileMath.h"

namespace {

using Vertex = BuildingTile::Vertex;

const QGeoCoordinate kCenter(47.3977419, 8.5455938);
constexpr double kHeight = 12.0;

/// Square around a center, counterclockwise from its south-west corner. The sides are in mercator meters.
QList<QGeoCoordinate> square(const QGeoCoordinate& center, double side)
{
    const QPointF world = TileMath::geoToWorld(center);
    const double half = side / 2.0;
    QList<QGeoCoordinate> ring;
    for (const QPointF& corner : {QPointF(-half, -half), QPointF(half, -half), QPointF(half, half), QPointF(-half, half)}) {
        ring.append(TileMath::worldToGeo(world + corner));
    }
    return ring;
}

QList<Vertex> verticesOf(const QByteArray& data)
{
    const auto* const first = reinterpret_cast<const Vertex*>(data.constData());
    return QList<Vertex>(first, first + (data.size() / qsizetype(sizeof(Vertex))));
}

}  // namespace

void BuildingGeometryTest::_extrudesFootprint_data()
{
    QTest::addColumn<QList<QGeoCoordinate>>("outline");
    QTest::addColumn<QList<QList<QGeoCoordinate>>>("holes");
    QTest::addColumn<double>("roofArea");
    QTest::addColumn<double>("wallLength");

    const QList<QGeoCoordinate> outline = square(kCenter, 40);
    const QList<QGeoCoordinate> hole = square(kCenter, 10);
    const QList<QGeoCoordinate> reversedOutline(outline.crbegin(), outline.crend());
    const QList<QGeoCoordinate> reversedHole(hole.crbegin(), hole.crend());
    const QList<QList<QGeoCoordinate>> noHoles;

    QTest::newRow("counterclockwise") << outline << noHoles << 1600.0 << 160.0;
    QTest::newRow("clockwise") << reversedOutline << noHoles << 1600.0 << 160.0;
    QTest::newRow("courtyard") << outline << QList<QList<QGeoCoordinate>>{hole} << 1500.0 << 200.0;
    QTest::newRow("clockwise courtyard") << outline << QList<QList<QGeoCoordinate>>{reversedHole} << 1500.0 << 200.0;
}

// The volume the triangles enclose is only right when each of them faces outward, courtyard walls included
void BuildingGeometryTest::_extrudesFootprint()
{
    QFETCH(const QList<QGeoCoordinate>, outline);
    QFETCH(const QList<QList<QGeoCoordinate>>, holes);
    QFETCH(const double, roofArea);
    QFETCH(const double, wallLength);

    const QList<BuildingTile> tiles = BuildingTile::fromFootprints({{.outline = outline, .holes = holes, .height = kHeight}});
    QCOMPARE(tiles.size(), 1);
    const QList<Vertex> vertices = verticesOf(tiles.first().vertexData());
    QCOMPARE(vertices.size() % 3, 0);

    const QPointF center = TileMath::geoToWorld(kCenter) - TileMath::geoToWorld(tiles.first().anchor());
    double roof = 0.0;
    double walls = 0.0;
    double volume = 0.0;
    for (qsizetype i = 0; i < vertices.size(); i += 3) {
        // About the middle of the missing floor, which then adds nothing to the volume
        const auto position = [&](qsizetype index) {
            const Vertex& vertex = vertices[index];
            return QVector3D(static_cast<float>(vertex.x - center.x()), static_cast<float>(vertex.y - center.y()), vertex.z + BuildingTile::kFoundationDepth);
        };
        const QVector3D a = position(i);
        const QVector3D doubleArea = QVector3D::crossProduct(position(i + 1) - a, position(i + 2) - a);
        const QVector3D normal(vertices[i].normalX, vertices[i].normalY, vertices[i].normalZ);
        QCOMPARE_GT(QVector3D::dotProduct(doubleArea.normalized(), normal), 0.999f);
        (normal.z() > 0.5f ? roof : walls) += doubleArea.length() / 2.0;
        volume += QVector3D::dotProduct(a, doubleArea) / 6.0;
    }
    const double wallHeight = kHeight + BuildingTile::kFoundationDepth;
    QCOMPARE_LT(std::abs(roof - roofArea), 1.0);
    QCOMPARE_LT(std::abs(walls - (wallLength * wallHeight)), 1.0);
    QCOMPARE_LT(std::abs(volume - (roofArea * wallHeight)), 10.0);
}

void BuildingGeometryTest::_leavesOutUnusableFootprints()
{
    const QList<QGeoCoordinate> line{kCenter, kCenter.atDistanceAndAzimuth(10, 90), kCenter};
    QVERIFY(BuildingTile::fromFootprints({
                                             {.outline = square(kCenter, 40), .holes = {}, .height = 0.0},
                                             {.outline = {kCenter, kCenter.atDistanceAndAzimuth(10, 90)}, .holes = {}, .height = kHeight},
                                             {.outline = line, .holes = {}, .height = kHeight},
                                         })
                .isEmpty());
}

void BuildingGeometryTest::_groupsBuildingsByTile()
{
    const QGeoCoordinate farAway = kCenter.atDistanceAndAzimuth(5000, 90);
    const QList<BuildingTile> tiles = BuildingTile::fromFootprints({
        {.outline = square(kCenter, 20), .holes = {}, .height = kHeight},
        {.outline = square(farAway, 20), .holes = {}, .height = kHeight},
        {.outline = square(kCenter, 10), .holes = {}, .height = kHeight},
    });
    QCOMPARE(tiles.size(), 2);
    QCOMPARE(tiles[0].buildings().size(), 2);
    QCOMPARE(tiles[1].buildings().size(), 1);
    QCOMPARE(tiles[0].buildings()[1].firstVertex, tiles[0].buildings()[0].vertexCount);
    QCOMPARE_LT(tiles[1].anchor().distanceTo(farAway), 1000.0);
}

void BuildingGeometryTest::_standsOnLowestGround()
{
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(kCenter, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    SurfacePatchModel surface;
    surface.setScene(&scene);

    const QList<BuildingTile> tiles = BuildingTile::fromFootprints({
        {.outline = square(kCenter, 100), .holes = {}, .height = kHeight},
        {.outline = square(kCenter.atDistanceAndAzimuth(200, 180), 100), .holes = {}, .height = kHeight},
    });
    QCOMPARE(tiles.size(), 1);
    BuildingGeometry geometry;
    geometry.setTile(tiles.first());
    geometry.setSurfaceModel(&surface);
    // Flat until the terrain is there
    QTRY_COMPARE_WITH_TIMEOUT(geometry.boundsMax().z(), static_cast<float>(kHeight), TestTimeout::shortMs());
    QCOMPARE(geometry.boundsMin().z(), -BuildingTile::kFoundationDepth);

    surface.setDebugHills(true);
    surface.drainUpdates();

    const auto buildingsAreOnTheGround = [&] {
        const QList<Vertex> vertices = verticesOf(geometry.vertexData());
        return std::ranges::all_of(tiles.first().buildings(), [&](const BuildingTile::Building& building) {
            double ground = std::numeric_limits<double>::max();
            for (const QGeoCoordinate& point : building.groundPoints) {
                ground = std::min(ground, surface.terrainDataHeightAt(point));
            }
            const auto first = vertices.cbegin() + building.firstVertex;
            const auto [lowest, highest] = std::minmax_element(first, first + building.vertexCount, [](const Vertex& a, const Vertex& b) { return a.z < b.z; });
            return (ground > 1.0) && (std::abs(lowest->z - (ground - BuildingTile::kFoundationDepth)) < 0.01) && (std::abs(highest->z - (ground + kHeight)) < 0.01);
        });
    };
    QTRY_VERIFY_WITH_TIMEOUT(buildingsAreOnTheGround(), TestTimeout::mediumMs());
}

void BuildingGeometryTest::_ignoresTerrainElsewhere()
{
    GeoMapCamera camera;
    camera.setViewportSize(QSizeF(800, 600));
    camera.lookAt(kCenter, 0, 45, 2000);
    GeoScene scene;
    scene.setCamera(&camera);
    SurfacePatchModel surface;
    surface.setScene(&scene);

    BuildingGeometry geometry;
    geometry.setTile(BuildingTile::fromFootprints({{.outline = square(kCenter, 100), .holes = {}, .height = kHeight}}).first());
    geometry.setSurfaceModel(&surface);
    geometry._rebuildTimer.stop();

    constexpr int kZoom = 14;
    const TileMath::TileKey ownTile = TileMath::tileForWorld(TileMath::geoToWorld(kCenter), kZoom);
    const auto insertTile = [&surface](const TileMath::TileKey& key) {
        return surface.heightField()->insertTile(key, {.width = 2, .height = 2, .heights = {100.f, 100.f, 100.f, 100.f}});
    };
    QVERIFY(insertTile({ownTile.x + 2, ownTile.y, kZoom}));
    QVERIFY(!geometry._rebuildTimer.isActive());
    QVERIFY(insertTile(ownTile));
    QVERIFY(geometry._rebuildTimer.isActive());

    // A new height field: everywhere
    geometry._rebuildTimer.stop();
    surface.setDebugHills(true);
    QVERIFY(geometry._rebuildTimer.isActive());
}

UT_REGISTER_TEST(BuildingGeometryTest)
