#include "TerrainTileTest.h"

#include <cmath>
#include <functional>
#include <numbers>

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>

#include "TerrainTile.h"

namespace {

/// A terrarium PNG of the heights @a heightAt gives for each pixel, in quarter meters as published
QByteArray terrariumPng(const std::function<double(int px, int py)>& heightAt, int size = TerrainTile::kSizePixels)
{
    QImage image(size, size, QImage::Format_RGB888);
    for (int py = 0; py < size; py++) {
        uchar* const row = image.scanLine(py);
        for (int px = 0; px < size; px++) {
            const int code = qRound((heightAt(px, py) + 32768.0) * 256.0);
            row[px * 3] = static_cast<uchar>((code >> 16) & 0xFF);
            row[(px * 3) + 1] = static_cast<uchar>((code >> 8) & 0xFF);
            row[(px * 3) + 2] = static_cast<uchar>(code & 0xFF);
        }
    }

    QByteArray png;
    QBuffer buffer(&png);
    (void) buffer.open(QIODevice::WriteOnly);
    (void) image.save(&buffer, "PNG");
    return png;
}

/// Where a position within a tile is on the ground: @a px and @a py in pixels from the tile's
/// north-west corner, so a pixel's center is at its index plus a half
QGeoCoordinate coordinateAt(const TerrainTile::Key& tile, double px, double py)
{
    const double worldPixels = static_cast<double>(TerrainTile::kTilesPerSide) * TerrainTile::kSizePixels;
    const double x = ((tile.x * TerrainTile::kSizePixels) + px) / worldPixels;
    const double y = ((tile.y * TerrainTile::kSizePixels) + py) / worldPixels;
    const double latitude = std::atan(std::sinh(std::numbers::pi * (1.0 - (2.0 * y)))) * (180.0 / std::numbers::pi);
    return QGeoCoordinate(latitude, (x * 360.0) - 180.0);
}

using Tiles = QHash<TerrainTile::Key, TerrainTile>;

double heightFrom(const Tiles& tiles, const TerrainSample& sample)
{
    return sample.height([&tiles](const TerrainTile::Key& key) -> const TerrainTile* {
        const auto it = tiles.constFind(key);
        return (it == tiles.constEnd()) ? nullptr : &it.value();
    });
}

const TerrainTile::Key kTile{.x = 4270, .y = 2915};

}  // namespace

void TerrainTileTest::_testPublishedTileHeights()
{
    // The published tile over the summit of Mauna Kea, data version 1.0.0. The heights expected of
    // it were sampled from it outside QGC, by a Python script using the decoder of tools/terrain:
    // they tie what QGC reads from a tile to the comparison of the tiles with the Auterion server
    // and with the Copernicus cells, made with that sampler when QGC switched to the tiles (#15506).
    QFile file(QStringLiteral(":/unittest/TerrainTile_13_558_3635.png"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const std::optional<TerrainTile> tile = TerrainTile::fromPng(file.readAll());
    QVERIFY(tile.has_value());
    const TerrainTile::Key key{.x = 558, .y = 3635};
    const Tiles tiles{{key, *tile}};

    struct Expected
    {
        double latitude;
        double longitude;
        double height;
    };

    const QList<Expected> expected = {
        {19.8207000, -155.4681000, 4201.225},  // the summit: 4207 m is published for it
        {19.8287254, -155.4565430, 3887.563}, {19.8169770, -155.4767561, 3990.812},
        {19.8444693, -155.4440975, 3749.999}, {19.8345548, -155.4652462, 3954.640},
        {19.8090070, -155.4354458, 3556.150}, {19.8488288, -155.4779148, 3754.251},
    };
    for (const Expected& point : expected) {
        const std::optional<TerrainSample> sample = TerrainSample::at(QGeoCoordinate(point.latitude, point.longitude));
        QVERIFY(sample.has_value());
        QCOMPARE(sample->tile(), key);
        // The expected heights are given to the millimeter
        QVERIFY2(std::abs(heightFrom(tiles, *sample) - point.height) < 0.002,
                 qPrintable(QStringLiteral("%1 at %2, %3")
                                .arg(heightFrom(tiles, *sample), 0, 'f', 3)
                                .arg(point.latitude, 0, 'f', 7)
                                .arg(point.longitude, 0, 'f', 7)));
    }
}

void TerrainTileTest::_testNotATile_data()
{
    QTest::addColumn<QByteArray>("body");

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("a web page") << QByteArray("<html>Sign in to continue</html>");
    QTest::newRow("truncated") << terrariumPng([](int, int) { return 0.0; }).left(100);
    QTest::newRow("another size") << terrariumPng([](int, int) { return 0.0; }, 512);
}

void TerrainTileTest::_testNotATile()
{
    QFETCH(QByteArray, body);

    QVERIFY(!TerrainTile::fromPng(body).has_value());
}

void TerrainTileTest::_testHeightBetweenPixelCenters()
{
    // Heights below sea level and of a quarter meter decode too
    const auto heightAt = [](int px, int py) { return -100.0 + (px * 2.0) + (py * 0.25); };
    const std::optional<TerrainTile> tile = TerrainTile::fromPng(terrariumPng(heightAt));
    QVERIFY(tile.has_value());
    const Tiles tiles{{kTile, *tile}};

    const std::optional<TerrainSample> center = TerrainSample::at(coordinateAt(kTile, 10.5, 20.5));
    QVERIFY(center.has_value());
    QCOMPARE(center->tile(), kTile);
    QVERIFY(center->neighborTiles().isEmpty());
    QCOMPARE(heightFrom(tiles, *center), heightAt(10, 20));

    // A quarter of the way east to the next center, and three quarters of the way south
    const std::optional<TerrainSample> between = TerrainSample::at(coordinateAt(kTile, 10.75, 21.25));
    QVERIFY(between.has_value());
    QVERIFY(std::abs(heightFrom(tiles, *between) - (heightAt(10, 20) + (0.25 * 2.0) + (0.75 * 0.25))) < 1e-6);

    // Nothing to read from
    QVERIFY(qIsNaN(heightFrom(Tiles(), *between)));
}

void TerrainTileTest::_testHeightNearATileEdge()
{
    // One slope across both tiles: a meter a pixel eastward
    const TerrainTile::Key east{.x = kTile.x + 1, .y = kTile.y};
    const std::optional<TerrainTile> westTile = TerrainTile::fromPng(terrariumPng([](int px, int) { return px; }));
    const std::optional<TerrainTile> eastTile =
        TerrainTile::fromPng(terrariumPng([](int px, int) { return TerrainTile::kSizePixels + px; }));
    QVERIFY(westTile.has_value());
    QVERIFY(eastTile.has_value());

    // A quarter of a pixel from the east edge: past the center of the tile's last pixel
    const std::optional<TerrainSample> sample =
        TerrainSample::at(coordinateAt(kTile, TerrainTile::kSizePixels - 0.25, 100.5));
    QVERIFY(sample.has_value());
    QCOMPARE(sample->tile(), kTile);
    QCOMPARE(sample->neighborTiles().count(), 1);
    QCOMPARE(sample->neighborTiles().first(), east);

    // With the neighbor the slope carries on across the edge
    const double height = heightFrom(Tiles{{kTile, *westTile}, {east, *eastTile}}, *sample);
    QVERIFY2(std::abs(height - 255.25) < 1e-6, qPrintable(QString::number(height, 'f', 6)));
    // Without it the tile's own last pixel stands in for the neighbor's first
    QCOMPARE(heightFrom(Tiles{{kTile, *westTile}}, *sample), 255.0);

    // At a corner three other tiles hold a pixel
    const std::optional<TerrainSample> corner = TerrainSample::at(coordinateAt(kTile, 0.25, 0.25));
    QVERIFY(corner.has_value());
    const auto neighbors = corner->neighborTiles();
    QCOMPARE(neighbors.count(), 3);
    QVERIFY(neighbors.contains(TerrainTile::Key{.x = kTile.x - 1, .y = kTile.y}));
    QVERIFY(neighbors.contains(TerrainTile::Key{.x = kTile.x, .y = kTile.y - 1}));
    QVERIFY(neighbors.contains(TerrainTile::Key{.x = kTile.x - 1, .y = kTile.y - 1}));
}

void TerrainTileTest::_testNeighborAcrossTheAntimeridian()
{
    const int lastColumn = TerrainTile::kTilesPerSide - 1;

    const std::optional<TerrainSample> west = TerrainSample::at(QGeoCoordinate(-16.85, 179.999999));
    QVERIFY(west.has_value());
    QCOMPARE(west->tile().x, lastColumn);
    QCOMPARE(west->neighborTiles().count(), 1);
    QCOMPARE(west->neighborTiles().first(), (TerrainTile::Key{.x = 0, .y = west->tile().y}));

    const std::optional<TerrainSample> east = TerrainSample::at(QGeoCoordinate(-16.85, -179.999999));
    QVERIFY(east.has_value());
    QCOMPARE(east->tile().x, 0);
    QCOMPARE(east->neighborTiles().first(), (TerrainTile::Key{.x = lastColumn, .y = east->tile().y}));

    // 180 degrees east and west are one meridian
    const std::optional<TerrainSample> onIt = TerrainSample::at(QGeoCoordinate(-16.85, 180.0));
    QVERIFY(onIt.has_value());
    QCOMPARE(onIt->tile().x, 0);
}

void TerrainTileTest::_testCoverage_data()
{
    QTest::addColumn<QGeoCoordinate>("coordinate");
    QTest::addColumn<bool>("covered");

    QTest::newRow("northern limit") << QGeoCoordinate(TerrainSample::kMaxLatitude, 10.0) << true;
    QTest::newRow("southern limit") << QGeoCoordinate(-TerrainSample::kMaxLatitude, 10.0) << true;
    QTest::newRow("north of the tiles") << QGeoCoordinate(85.06, 10.0) << false;
    QTest::newRow("south of the tiles") << QGeoCoordinate(-85.06, 10.0) << false;
    QTest::newRow("no coordinate") << QGeoCoordinate() << false;

    // Not taken for 170 degrees west: nothing else in QGC accepts such a longitude either
    QGeoCoordinate beyondTheAntimeridian(10.0, 10.0);
    beyondTheAntimeridian.setLongitude(190.0);
    QTest::newRow("longitude beyond 180") << beyondTheAntimeridian << false;
}

void TerrainTileTest::_testCoverage()
{
    QFETCH(QGeoCoordinate, coordinate);
    QFETCH(bool, covered);

    const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
    QCOMPARE(sample.has_value(), covered);
    if (sample) {
        QVERIFY(sample->tile().y >= 0);
        QVERIFY(sample->tile().y < TerrainTile::kTilesPerSide);
    }
}

void TerrainTileTest::_testNoNeighborBeyondTheNorthernmostRow()
{
    const TerrainTile::Key top{.x = 100, .y = 0};
    const std::optional<TerrainTile> tile = TerrainTile::fromPng(terrariumPng([](int, int py) { return py; }));
    QVERIFY(tile.has_value());

    const std::optional<TerrainSample> sample = TerrainSample::at(coordinateAt(top, 100.5, 0.25));
    QVERIFY(sample.has_value());
    QCOMPARE(sample->tile(), top);
    QVERIFY(sample->neighborTiles().isEmpty());
    QCOMPARE(heightFrom(Tiles{{top, *tile}}, *sample), 0.0);
}

UT_REGISTER_TEST(TerrainTileTest, TestLabel::Unit, TestLabel::Terrain)
