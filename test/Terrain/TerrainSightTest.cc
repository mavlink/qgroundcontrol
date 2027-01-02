#include "TerrainSightTest.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QTemporaryDir>

#include "Fixtures/SightObstacleTile.h"
#include "TerrainSight.h"
#include "TerrariumImage.h"
#include "TileMath.h"
#include "UnitTestCoords.h"

namespace {

constexpr double kEyeHeight = 2.0;

/// The earth as radio waves see it, 4/3 of its size
constexpr double kEffectiveEarthRadius = UnitTestTerrainData::earthsRadiusMts * 4.0 / 3.0;

bool neverCancelled()
{
    return false;
}

/// Makes the tile of a key
using TileMaker = std::function<TerrainTile(const TerrainTile::Key& key)>;

/// Terrain with the height that heightAt gives for each pixel of the world
TileMaker terrainWith(const std::function<double(int px, int py)>& heightAt)
{
    return [heightAt](const TerrainTile::Key& key) {
        const auto heightInTile = [&](int px, int py) { return heightAt((key.x * TerrainTile::kSizePixels) + px, (key.y * TerrainTile::kSizePixels) + py); };
        return TerrainTile::fromImage(terrariumImage(heightInTile)).value();
    };
}

/// The sea. All of its tiles share their heights, so that many of them cost nothing.
TileMaker sea()
{
    return [tile = terrainWith([](int, int) { return 0.0; })(TerrainTile::Key())](const TerrainTile::Key&) { return tile; };
}

TerrainSight::TerrainBlock blockOf(const TerrainSight::TileSelection& selection, const TileMaker& makeTile)
{
    QHash<TerrainTile::Key, TerrainTile> tiles;
    for (const TerrainTile::Key& key : selection.keys) {
        tiles.insert(key, makeTile(key));
    }
    return TerrainSight::TerrainBlock(selection.tileRect, tiles);
}

/// The lowest altitudes in sight, with those tiles alone that tilesForSightFloors asks for
QList<double> floorsOver(const TileMaker& makeTile, const TerrainSight::Observer& observer, const QList<QGeoCoordinate>& path)
{
    const std::optional<TerrainSight::TileSelection> selection = TerrainSight::tilesForSightFloors(observer, path);
    return selection ? TerrainSight::sightFloors(blockOf(*selection, makeTile), observer, path, neverCancelled) : QList<double>();
}

/// The place at a pixel position, the inverse of TerrainSight::pixelFor
QGeoCoordinate placeAt(const QPointF& pixel)
{
    const double pixelMeters = TileMath::metersPerPixelAtZoom(TerrainTile::kZoom);
    const double halfWorld = TileMath::worldSize() / 2.0;
    return TileMath::worldToGeo(QPointF((pixel.x() * pixelMeters) - halfWorld, halfWorld - (pixel.y() * pixelMeters)));
}

/// Hills and valleys, with ridges between them
double roughHeight(int px, int py)
{
    return 300.0 + (80.0 * std::sin(px / 37.0) * std::cos(py / 29.0)) + (20.0 * std::sin((px / 7.3) + (py / 11.9)));
}

/// The same hills from some pixel of the world on, also where they go on beyond its edge
TileMaker roughTerrainFrom(int firstPixel)
{
    return terrainWith([firstPixel](int px, int py) {
        const int fromFirst = px - firstPixel;
        return roughHeight((fromFirst < -(TerrainSight::kWorldPixels / 2)) ? (fromFirst + TerrainSight::kWorldPixels) : fromFirst, py);
    });
}

/// A path over these hills
QList<QGeoCoordinate> roughPathFrom(int firstPixel)
{
    QList<QGeoCoordinate> path;
    for (int i = 0; i < 10; i++) {
        path.append(placeAt(QPointF(firstPixel + 0.3 + (16.0 * i), 1148000.6 + (9.0 * i))));
    }
    return path;
}

}  // namespace

void TerrainSightTest::_testPixels()
{
    constexpr double kWorld = TerrainSight::kWorldPixels;

    const std::optional<QPointF> middle = TerrainSight::pixelFor(QGeoCoordinate(0.0, 0.0));
    QVERIFY(middle.has_value());
    QCOMPARE(*middle, QPointF(kWorld / 2.0, kWorld / 2.0));

    // Without a reference it is the pixel in the world itself, wherever that is
    const QGeoCoordinate east(-16.85, 179.9);
    const QGeoCoordinate west(-16.85, -179.9);
    const double eastX = TerrainSight::pixelFor(east)->x();
    const double westX = TerrainSight::pixelFor(west)->x();
    QVERIFY((eastX > 0.0) && (eastX < kWorld));
    QVERIFY((westX > 0.0) && (westX < kWorld));
    // Beside a point near the edge of the world it goes on beyond that
    QCOMPARE(TerrainSight::pixelFor(west, eastX)->x(), westX + kWorld);
    QCOMPARE(TerrainSight::pixelFor(east, westX)->x(), eastX - kWorld);
    QCOMPARE_COORDS(placeAt(QPointF(westX + kWorld, TerrainSight::pixelFor(west)->y())), west, 0.001);

    QVERIFY(!TerrainSight::pixelFor(QGeoCoordinate()).has_value());
    // The tiles end at 85.05 degrees in the north and in the south
    QVERIFY(!TerrainSight::pixelFor(QGeoCoordinate(86.0, 10.0)).has_value());
    QVERIFY(!TerrainSight::pixelFor(QGeoCoordinate(-86.0, 10.0)).has_value());
}

void TerrainSightTest::_testFloorBehindAWall_data()
{
    QTest::addColumn<QPointF>("line");     // from the observer to the point, in pixels
    QTest::addColumn<int>("wallColumns");  // how many columns or rows of pixels away the wall is
    QTest::addColumn<int>("wallRows");

    QTest::newRow("to the east") << QPointF(150.0, 0.0) << 60 << 0;
    QTest::newRow("to the west") << QPointF(-150.0, 0.0) << -60 << 0;
    QTest::newRow("to the south") << QPointF(0.0, 150.0) << 0 << 60;
    QTest::newRow("to the north") << QPointF(0.0, -150.0) << 0 << -60;
    // The wall runs nearly along the line: few columns or rows lie between the observer and the point
    QTest::newRow("a wall to the south, seen askew") << QPointF(40.0, 150.0) << 16 << 0;
    QTest::newRow("a wall to the west, seen askew") << QPointF(-150.0, -40.0) << 0 << -16;
}

void TerrainSightTest::_testFloorBehindAWall()
{
    QFETCH(QPointF, line);
    QFETCH(int, wallColumns);
    QFETCH(int, wallRows);

    // A wall of a single row of pixels in flat ground, and an observer who does not stand on the center of a pixel: a
    // height read beside the wall's own row would be too low
    constexpr double kWallHeight = 50.0;
    const QPoint eyePixel(1100000, 1048000);
    const QPointF eye = QPointF(eyePixel) + QPointF(0.3, 0.8);
    const TileMaker terrain = terrainWith([&](int px, int py) {
        const bool inWall = (wallColumns != 0) ? (px == (eyePixel.x() + wallColumns)) : (py == (eyePixel.y() + wallRows));
        return inWall ? kWallHeight : 0.0;
    });
    const TerrainSight::Observer observer{.coordinate = placeAt(eye), .height = kEyeHeight};
    const QList<QGeoCoordinate> path = {placeAt(eye + (line * 0.25)), placeAt(eye + line)};

    const QList<double> floors = floorsOver(terrain, observer, path);
    QCOMPARE(floors.count(), 2);

    // In front of the wall only the ground hides
    QCOMPARE(floors[0], 0.0);

    // Behind it, what is below the line over the wall's top. The earth drops away below that line.
    const double toWall = (wallColumns != 0) ? ((wallColumns + 0.5 - 0.3) / line.x()) : ((wallRows + 0.5 - 0.8) / line.y());
    const double distance = observer.coordinate.distanceTo(path[1]);
    const double drop = distance * distance * (1.0 - toWall) / (2.0 * kEffectiveEarthRadius);
    QCOMPARE_FUZZY(floors[1], kEyeHeight + ((kWallHeight - kEyeHeight) / toWall) + drop, 0.01);
}

void TerrainSightTest::_testFloorBeyondTheHorizon_data()
{
    QTest::addColumn<QGeoCoordinate>("from");
    QTest::addColumn<double>("azimuth");
    QTest::addColumn<double>("distance");

    QTest::newRow("before the horizon") << QGeoCoordinate(0.0, 10.0) << 90.0 << 5000.0;
    QTest::newRow("20 km") << QGeoCoordinate(0.0, 10.0) << 90.0 << 20000.0;
    QTest::newRow("100 km") << QGeoCoordinate(0.0, 10.0) << 45.0 << 100000.0;
    QTest::newRow("100 km, far north") << QGeoCoordinate(70.0, 10.0) << 0.0 << 100000.0;
    QTest::newRow("100 km, far south, over the antimeridian") << QGeoCoordinate(-78.0, 179.0) << 90.0 << 100000.0;
}

void TerrainSightTest::_testFloorBeyondTheHorizon()
{
    QFETCH(QGeoCoordinate, from);
    QFETCH(double, azimuth);
    QFETCH(double, distance);

    const QGeoCoordinate point = from.atDistanceAndAzimuth(distance, azimuth);
    const QList<double> floors = floorsOver(sea(), TerrainSight::Observer{.coordinate = from, .height = kEyeHeight}, {point});
    QCOMPARE(floors.count(), 1);

    // The sea hides what is below the line that touches it at the horizon
    const double horizon = std::sqrt(2.0 * kEffectiveEarthRadius * kEyeHeight);
    const double beyond = std::max(distance - horizon, 0.0);
    const double expected = beyond * beyond / (2.0 * kEffectiveEarthRadius);
    // Distances of the map and of QGeoCoordinate differ by 0.1%
    QCOMPARE_FUZZY(floors[0], expected, 0.01 + (0.005 * expected));
}

void TerrainSightTest::_testFloorsAcrossTheAntimeridian()
{
    const int inside = 100 * TerrainTile::kSizePixels;
    // Seen from the observer, at the end of the path, nearly all of it lies west of the world
    const int atEdge = TerrainSight::kWorldPixels - 130;
    const auto floorsFrom = [](int firstPixel) {
        const QList<QGeoCoordinate> path = roughPathFrom(firstPixel);
        return floorsOver(roughTerrainFrom(firstPixel), TerrainSight::Observer{.coordinate = path.last(), .height = kEyeHeight}, path);
    };
    const QList<double> expected = floorsFrom(inside);
    const QList<double> actual = floorsFrom(atEdge);
    QCOMPARE(expected.count(), 10);
    QCOMPARE(actual.count(), expected.count());
    for (qsizetype i = 0; i < expected.count(); i++) {
        QCOMPARE_FUZZY(actual[i], expected[i], 0.01);
    }

    // The observer is found too in a block that lies beyond the edge of the world for the most part
    const QList<QGeoCoordinate> path = roughPathFrom(atEdge);
    const TerrainSight::Observer observer{.coordinate = path.last(), .height = kEyeHeight};
    TerrainSight::TileSelection selection = TerrainSight::tilesForSightFloors(observer, path).value();
    const TerrainSight::TerrainBlock block = blockOf(selection, roughTerrainFrom(atEdge));
    selection.tileRect.translate(TerrainTile::kTilesPerSide, 0);
    const TerrainSight::TerrainBlock copy = blockOf(selection, roughTerrainFrom(atEdge));
    const QList<double> floorsInBlock = TerrainSight::sightFloors(block, observer, path, neverCancelled);
    const QList<double> floorsInCopy = TerrainSight::sightFloors(copy, observer, path, neverCancelled);
    QCOMPARE(floorsInCopy.count(), floorsInBlock.count());
    for (qsizetype i = 0; i < floorsInBlock.count(); i++) {
        QCOMPARE_FUZZY(floorsInCopy[i], floorsInBlock[i], 0.01);
    }
}

void TerrainSightTest::_testEveryTileUnderALineIsSelected()
{
    // A line that cuts off the corner of a tile
    QList<std::pair<QGeoCoordinate, QGeoCoordinate>> lines = {{QGeoCoordinate(47.398465, 8.524876), QGeoCoordinate(47.388704, 8.539982)}};
    // Lines in all directions, up to four tiles long. All of them begin and end on the centers or the edges of pixels, so
    // that many run along the edges of tiles or through their corners.
    std::mt19937 random(1);
    const auto randomPixel = [&random]() { return (QPointF(static_cast<int>(random() % 2048), static_cast<int>(random() % 2048)) / 2.0) + QPointF(1000000.0, 700000.0); };
    for (int i = 0; i < 500; i++) {
        lines.append({placeAt(randomPixel()), placeAt(randomPixel())});
    }

    const TileMaker terrain = sea();
    for (const auto& [from, to] : std::as_const(lines)) {
        const QList<double> floors = floorsOver(terrain, TerrainSight::Observer{.coordinate = from, .height = kEyeHeight}, {to});
        QCOMPARE(floors.count(), 1);
        QVERIFY2(!qIsNaN(floors[0]),
                 qPrintable(QStringLiteral("a tile is missing between %1, %2 and %3, %4")
                                .arg(from.latitude(), 0, 'f', 9)
                                .arg(from.longitude(), 0, 'f', 9)
                                .arg(to.latitude(), 0, 'f', 9)
                                .arg(to.longitude(), 0, 'f', 9)));
    }

    // Askew over 20 columns and 20 rows of tiles, a line passes through about 40 of the 400
    const QPointF corner(1000000.0, 1000000.0);
    const std::optional<TerrainSight::TileSelection> askew =
        TerrainSight::tilesForSightFloors(TerrainSight::Observer{.coordinate = placeAt(corner), .height = kEyeHeight}, {placeAt(corner + QPointF(5000.0, 5050.0))});
    QVERIFY(askew.has_value());
    QVERIFY2(askew->keys.count() <= 45, qPrintable(QString::number(askew->keys.count())));
}

void TerrainSightTest::_testTooManyTiles()
{
    // From an observer in the Alps to a path along the equator there are about 1,400 tiles under a line, and hundreds of
    // thousands under all of them. Listing those would hold up the main thread, only to be told that they are too many.
    const TerrainSight::Observer observer{.coordinate = QGeoCoordinate(47.4, 8.5), .height = kEyeHeight};
    QList<QGeoCoordinate> path;
    for (int i = 0; i < 1000; i++) {
        path.append(QGeoCoordinate(0.0, i * 0.02));
    }
    const std::optional<TerrainSight::TileSelection> selection = TerrainSight::tilesForSightFloors(observer, path);
    QVERIFY(selection.has_value());
    QVERIFY(selection->keys.count() > TerrainSight::kMaxTiles);
    QVERIFY2(selection->keys.count() < 2000, qPrintable(QString::number(selection->keys.count())));
}

void TerrainSightTest::_testMissingTerrainIsUnknown()
{
    // A line to the east over three tiles, of which the second is not there
    const QPointF eye((4290 * 256) + 100.3, (2868 * 256) + 100.8);
    const TerrainSight::Observer observer{.coordinate = placeAt(eye), .height = kEyeHeight};
    const QPointF inGap = eye + QPointF(256.0, 0.0);
    const QList<QGeoCoordinate> path = {placeAt(eye + QPointF(100.0, 0.0)), placeAt(inGap), placeAt(eye + QPointF(512.0, 0.0)), QGeoCoordinate(86.0, 8.0)};
    std::optional<TerrainSight::TileSelection> selection = TerrainSight::tilesForSightFloors(observer, path);
    QVERIFY(selection.has_value());
    QCOMPARE(selection->keys.count(), 3);
    QVERIFY(selection->keys.remove(TerrainTile::Key{.x = 4291, .y = 2868}));
    const TerrainSight::TerrainBlock block = blockOf(*selection, sea());

    // Unknown, neither the sea at 0 m nor in sight
    QVERIFY(qIsNaN(block.heightAt(inGap)));
    QVERIFY(qIsNaN(block.heightAtPixel(0, 0)));
    const QList<double> floors = TerrainSight::sightFloors(block, observer, path, neverCancelled);
    QCOMPARE(floors.count(), path.count());
    QCOMPARE(floors[0], 0.0);
    QVERIFY(qIsNaN(floors[1]));
    QVERIFY(qIsNaN(floors[2]));
    // North of the tiles there is no terrain at all
    QVERIFY(qIsNaN(floors[3]));
    QVERIFY(!TerrainSight::tilesForSightFloors(observer, {path[3]}).has_value());

    // Nothing is known of what an observer sees whose own terrain is not there, not even of what is right beside
    const QPointF edge(4291 * 256, eye.y());
    const TerrainSight::Observer lost{.coordinate = placeAt(edge + QPointF(0.3, 0.0)), .height = kEyeHeight};
    QVERIFY(qIsNaN(TerrainSight::sightFloors(block, lost, {placeAt(edge - QPointF(0.1, 0.0))}, neverCancelled).value(0)));
    const TerrainSight::Observer outside{.coordinate = QGeoCoordinate(86.0, 8.0), .height = kEyeHeight};
    QVERIFY(!TerrainSight::tilesForSightFloors(outside, path).has_value());
    QVERIFY(qIsNaN(TerrainSight::sightFloors(block, outside, {path[0]}, neverCancelled).value(0)));
}

void TerrainSightTest::_testOfflineObstacles_data()
{
    QTest::addColumn<int>("trees");
    QTest::addColumn<int>("roofs");
    QTest::addColumn<int>("correction");

    QTest::newRow("trees") << 7 << 0 << 0;
    QTest::newRow("building") << 0 << 9 << 0;
    QTest::newRow("taller tree, ground corrected") << 12 << 9 << 1;
    QTest::newRow("taller roof, ground corrected") << 4 << 9 << 1;
    QTest::newRow("open ground") << 0 << 0 << 0;
}

void TerrainSightTest::_testOfflineObstacles()
{
    QFETCH(int, trees);
    QFETCH(int, roofs);
    QFETCH(int, correction);

    // A one-pixel wall across the sight line. Everything beyond column 160 has unknown coverage.
    QTemporaryDir data;
    QVERIFY(data.isValid());
    const QDir folder(data.path());
    QImage layer(TerrainTile::kSizePixels, TerrainTile::kSizePixels, QImage::Format_RGBA8888);
    layer.fill(Qt::transparent);
    for (int y = 0; y < layer.height(); ++y) {
        for (int x = 0; x < 160; ++x) {
            layer.setPixelColor(x, y, QColor(x == 64 ? trees : 0, x == 64 ? roofs : 0, correction, 255));
        }
    }
    QVERIFY(TestFixtures::writeSightObstacleTile(folder, {.x = 4100, .y = 4096}, layer));

    const QPointF origin(4100 * 256, 4096 * 256);
    const QPointF eye = origin + QPointF(32.25, 32.25);
    const TerrainSight::Observer observer{.coordinate = placeAt(eye), .height = kEyeHeight};
    const QList<QGeoCoordinate> path{placeAt(eye + QPointF(96, 0)), placeAt(eye + QPointF(168, 0))};
    const auto selection = TerrainSight::tilesForSightFloors(observer, path);
    QVERIFY(selection.has_value());
    constexpr double kTerrain = 10;
    auto block = blockOf(*selection, terrainWith([](int, int) { return kTerrain; }));
    QCOMPARE(TerrainSight::sightFloors(block, observer, path, neverCancelled).first(), kTerrain);

    block.loadObstacles(data.path(), neverCancelled);
    const QList<double> floors = TerrainSight::sightFloors(block, observer, path, neverCancelled);
    QCOMPARE(floors.count(), 2);
    const double ground = kTerrain - correction;
    const double eyeAltitude = ground + kEyeHeight;
    const double wall = ground + std::max(trees, roofs);
    const double fraction = (64.5 - 32.25) / 96.0;
    const double distance = observer.coordinate.distanceTo(path.first());
    const double drop = distance * distance * (1.0 - fraction) / (2.0 * kEffectiveEarthRadius);
    QCOMPARE_FUZZY(floors.first(), std::max(kTerrain, eyeAltitude + ((wall - eyeAltitude) / fraction) + drop), 0.01);
    QVERIFY(qIsNaN(floors.last()));
    QCOMPARE(block.heightAt(eye), kTerrain);

    // Mismatched and missing files both make the result unknown, even after a successful check.
    layer.fill(Qt::white);
    const QString filename = folder.filePath(QStringLiteral("13/4100/4096.png"));
    QVERIFY(layer.save(filename));
    block.loadObstacles(data.path(), neverCancelled);
    QVERIFY(qIsNaN(TerrainSight::sightFloors(block, observer, path, neverCancelled).first()));
    QVERIFY(QFile::remove(filename));
    block.loadObstacles(data.path(), neverCancelled);
    QVERIFY(qIsNaN(TerrainSight::sightFloors(block, observer, path, neverCancelled).first()));
}

void TerrainSightTest::_testInvalidObstacleCoverage_data()
{
    QTest::addColumn<int>("size");
    QTest::addColumn<bool>("hasAlpha");
    QTest::addColumn<int>("alpha");
    QTest::addColumn<bool>("breakManifest");

    constexpr int kSize = TerrainTile::kSizePixels;
    QTest::newRow("wrong size") << kSize / 2 << true << 255 << false;
    QTest::newRow("RGB without coverage") << kSize << false << 255 << false;
    QTest::newRow("partial alpha") << kSize << true << 254 << false;
    QTest::newRow("unreadable manifest") << kSize << true << 255 << true;
}

void TerrainSightTest::_testInvalidObstacleCoverage()
{
    QFETCH(int, size);
    QFETCH(bool, hasAlpha);
    QFETCH(int, alpha);
    QFETCH(bool, breakManifest);

    QTemporaryDir data;
    QVERIFY(data.isValid());
    const QDir folder(data.path());
    QImage image(size, size, hasAlpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    image.fill(QColor(0, 0, 0, alpha));
    QVERIFY(TestFixtures::writeSightObstacleTile(folder, {.x = 4100, .y = 4096}, image));
    if (breakManifest) {
        QFile manifest(folder.filePath(QStringLiteral("coverage.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        QCOMPARE(manifest.write("{"), 1);
    }

    const QPointF eye((4100 * 256) + 32.25, (4096 * 256) + 32.25);
    const TerrainSight::Observer observer{.coordinate = placeAt(eye), .height = kEyeHeight};
    const QList<QGeoCoordinate> path{placeAt(eye + QPointF(48, 0))};
    const auto selection = TerrainSight::tilesForSightFloors(observer, path);
    QVERIFY(selection.has_value());
    TerrainSight::TerrainBlock block = blockOf(*selection, sea());
    QCOMPARE(TerrainSight::sightFloors(block, observer, path, neverCancelled).first(), 0.);
    block.loadObstacles(data.path(), neverCancelled);
    const auto floors = TerrainSight::sightFloors(block, observer, path, neverCancelled);
    QCOMPARE(floors.count(), 1);
    QVERIFY(qIsNaN(floors.first()));
    QCOMPARE(block.heightAt(eye), 0.);
}

void TerrainSightTest::_testCancelledCheckGivesNothing()
{
    const QPointF start((4290 * 256) + 100.0, (2868 * 256) + 100.0);
    const QList<QGeoCoordinate> path = {placeAt(start), placeAt(start + QPointF(10.0, 0.0)), placeAt(start + QPointF(20.0, 0.0))};
    const TerrainSight::Observer observer{.coordinate = path[0], .height = kEyeHeight};
    const TerrainSight::TerrainBlock block = blockOf(TerrainSight::tilesForSightFloors(observer, path).value(), sea());

    int asked = 0;
    QVERIFY(TerrainSight::sightFloors(block, observer, path, [&asked]() { return ++asked >= 2; }).isEmpty());
    QCOMPARE(asked, 2);
}

UT_REGISTER_TEST(TerrainSightTest)
