#include "TerrainTile.h"

#include <cmath>
#include <numbers>

#include <QtCore/QHashFunctions>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>

#include "ElevationMapProvider.h"

static_assert(TerrainTile::kZoom == QGCTerrainElevationProvider::kMaxZoom,
              "terrain heights are read from the highest zoom of the published tiles");
static_assert(TerrainTile::kSizePixels == QGCTerrainElevationProvider::kTileSizePixels);

std::optional<TerrainTile> TerrainTile::fromPng(const QByteArray& png)
{
    QImage image;
    if (!image.loadFromData(png, "PNG") || (image.width() != kSizePixels) || (image.height() != kSizePixels)) {
        return std::nullopt;
    }
    image = image.convertToFormat(QImage::Format_RGB888);

    TerrainTile tile;
    tile._heights.reserve(static_cast<qsizetype>(kSizePixels) * kSizePixels);
    for (int py = 0; py < kSizePixels; py++) {
        const uchar* const row = image.constScanLine(py);
        for (qsizetype px = 0; px < kSizePixels; px++) {
            const uchar* const rgb = row + (px * 3);
            // Terrarium encoding
            tile._heights.append(static_cast<float>((rgb[0] * 256.0) + rgb[1] + (rgb[2] / 256.0) - 32768.0));
        }
    }
    return tile;
}

size_t qHash(const TerrainTile::Key& key, size_t seed) noexcept
{
    return qHashMulti(seed, key.x, key.y);
}

std::optional<TerrainSample> TerrainSample::at(const QGeoCoordinate& coordinate)
{
    if (!coordinate.isValid() || (std::abs(coordinate.latitude()) > kMaxLatitude)) {
        return std::nullopt;
    }

    // Web Mercator, in pixels of the whole world from its north-west corner
    const double worldPixels = static_cast<double>(TerrainTile::kTilesPerSide) * TerrainTile::kSizePixels;
    const double latitude = coordinate.latitude() * (std::numbers::pi / 180.0);
    double x = ((coordinate.longitude() + 180.0) / 360.0) * worldPixels;
    const double y = ((1.0 - (std::asinh(std::tan(latitude)) / std::numbers::pi)) / 2.0) * worldPixels;
    if (x >= worldPixels) {
        // 180 degrees east is the west edge. No valid coordinate lies further east.
        x -= worldPixels;
    }

    TerrainSample sample;
    sample._tile.x =
        qBound(0, static_cast<int>(std::floor(x / TerrainTile::kSizePixels)), TerrainTile::kTilesPerSide - 1);
    sample._tile.y =
        qBound(0, static_cast<int>(std::floor(y / TerrainTile::kSizePixels)), TerrainTile::kTilesPerSide - 1);

    // A pixel's center is half a pixel in from its edges
    const double px = x - (static_cast<double>(sample._tile.x) * TerrainTile::kSizePixels) - 0.5;
    const double py = y - (static_cast<double>(sample._tile.y) * TerrainTile::kSizePixels) - 0.5;
    sample._px = qBound(-1, static_cast<int>(std::floor(px)), TerrainTile::kSizePixels - 1);
    sample._py = qBound(-1, static_cast<int>(std::floor(py)), TerrainTile::kSizePixels - 1);
    sample._fx = qBound(0.0, px - sample._px, 1.0);
    sample._fy = qBound(0.0, py - sample._py, 1.0);
    return sample;
}

std::optional<TerrainTile::Key> TerrainSample::_neighbor(int dx, int dy) const
{
    const int y = _tile.y + dy;
    if ((y < 0) || (y >= TerrainTile::kTilesPerSide)) {
        return std::nullopt;
    }
    return TerrainTile::Key{.x = (_tile.x + dx + TerrainTile::kTilesPerSide) % TerrainTile::kTilesPerSide, .y = y};
}

QVarLengthArray<TerrainTile::Key, 3> TerrainSample::neighborTiles() const
{
    const int dx = (_px < 0) ? -1 : _tileOffset(_px + 1);
    const int dy = (_py < 0) ? -1 : _tileOffset(_py + 1);

    QVarLengthArray<TerrainTile::Key, 3> tiles;
    const auto add = [this, &tiles](int tileDx, int tileDy) {
        if (const std::optional<TerrainTile::Key> key = _neighbor(tileDx, tileDy)) {
            tiles.append(*key);
        }
    };
    if (dx != 0) {
        add(dx, 0);
    }
    if (dy != 0) {
        add(0, dy);
    }
    if ((dx != 0) && (dy != 0)) {
        add(dx, dy);
    }
    return tiles;
}
