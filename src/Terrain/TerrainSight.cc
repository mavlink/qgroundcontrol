#include "TerrainSight.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <QtCore/QBuffer>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QtMath>
#include <QtGui/QImageReader>

#include "TileMath.h"

namespace TerrainSight {

namespace {

constexpr int kTilePixels = TerrainTile::kSizePixels;

/// Over a distance d the ground drops by d * d * kCurvature below a line that is level where it starts
constexpr double kMeanEarthRadius = 6371008.8;
constexpr double kCurvature = 1.0 / (2.0 * (4.0 / 3.0) * kMeanEarthRadius);

int tileIndex(double pixel)
{
    return qFloor(pixel / kTilePixels);
}

/// Meters on the ground from one pixel to the next
double metersPerPixel(double latitude)
{
    return TileMath::metersPerPixelAtZoom(TerrainTile::kZoom) / TileMath::mercatorScale(latitude);
}

/// The columns and rows of tiles that hold an area
QRect tileRectFor(const QRect& area)
{
    return QRect(QPoint(tileIndex(area.left()), tileIndex(area.top())), QPoint(tileIndex(area.right()), tileIndex(area.bottom())));
}

/// In place of std::floor and std::lerp: their care for special values is not needed here and adds up to a fifth to the
/// time
int fastFloor(double value)
{
    const int truncated = static_cast<int>(value);
    return (value < truncated) ? (truncated - 1) : truncated;
}

template <typename T>
T fastLerp(T from, T to, T fraction)
{
    return from + ((to - from) * fraction);
}

/// Calls visit with each whole number between two others, both excluded, and the fraction of the way there
template <typename Visit>
void forEachWholeBetween(double from, double to, Visit visit)
{
    const int first = qFloor(std::min(from, to)) + 1;
    const int end = qCeil(std::max(from, to));
    if (first >= end) {
        return;
    }
    const double perWhole = 1.0 / (to - from);
    for (int whole = first; whole < end; whole++) {
        visit(whole, (whole - from) * perWhole);
    }
}

/// The lowest altitude at the end of a line at which it is seen from the start of the line
double sightFloor(const TerrainBlock& block, const QPointF& start, double startAltitude, const QPointF& end, double distance)
{
    // The ground under the end hides what is below it
    double floor = block.sightHeight(end, TerrainBlock::Surface::Obstructions);
    bool known = !qIsNaN(floor) && !qIsNaN(startAltitude);
    const double drop = distance * distance * kCurvature;
    const auto raiseFloorOver = [&](double fraction, double height) {
        known = known && !qIsNaN(height);
        floor = std::max(floor, startAltitude + ((height - startAltitude) / fraction) + (drop * (1.0 - fraction)));
    };

    // The terrain is straight between the pixel centers of a row or a column. Reading it wherever the line crosses one
    // finds the crests that reading it at even steps misses. Only what bulges inside a cell, between two crossings, is
    // left out.
    const QPointF from = start - QPointF(0.5, 0.5);
    const QPointF line = end - start;
    forEachWholeBetween(from.x(), from.x() + line.x(), [&](int px, double fraction) {
        const double y = from.y() + (line.y() * fraction);
        const int py = fastFloor(y);
        raiseFloorOver(fraction, fastLerp(block.heightAtPixel(px, py), block.heightAtPixel(px, py + 1), y - py));
    });
    forEachWholeBetween(from.y(), from.y() + line.y(), [&](int py, double fraction) {
        const double x = from.x() + (line.x() * fraction);
        const int px = fastFloor(x);
        raiseFloorOver(fraction, fastLerp(block.heightAtPixel(px, py), block.heightAtPixel(px + 1, py), x - px));
    });
    return known ? floor : qQNaN();
}

/// Calls visit with the column and row of each tile that sightFloor reads for a line
template <typename Visit>
void forEachTileUnder(const QPointF& start, const QPointF& end, Visit visit)
{
    // Between two pixel centers the heights at both are read, so up to a pixel beside the line. A little more, for rounding.
    constexpr double kMargin = 1.01;
    const QPointF from = start - QPointF(0.5, 0.5);
    const QPointF line = end - start;
    const double west = std::min(from.x(), from.x() + line.x());
    const double east = std::max(from.x(), from.x() + line.x());
    const auto yAt = [&](double x) { return from.y() + (line.y() * ((std::clamp(x, west, east) - from.x()) / line.x())); };

    const int lastColumn = tileIndex(east + kMargin);
    for (int column = tileIndex(west - kMargin); column <= lastColumn; column++) {
        // Where the line enters and leaves the column of tiles
        const double y1 = (west < east) ? yAt((column * kTilePixels) - kMargin) : from.y();
        const double y2 = (west < east) ? yAt(((column + 1) * kTilePixels) + kMargin) : (from.y() + line.y());
        const int lastRow = tileIndex(std::max(y1, y2) + kMargin);
        for (int row = tileIndex(std::min(y1, y2) - kMargin); row <= lastRow; row++) {
            visit(column, row);
        }
    }
}

}  // namespace

std::optional<QPointF> pixelFor(const QGeoCoordinate& coordinate, double referenceX)
{
    if (!coordinate.isValid() || (std::abs(coordinate.latitude()) > TerrainSample::kMaxLatitude)) {
        return std::nullopt;
    }
    const double halfWorld = TileMath::worldSize() / 2.0;
    const double pixelMeters = TileMath::metersPerPixelAtZoom(TerrainTile::kZoom);
    const QPointF world = TileMath::geoToWorld(coordinate);
    const double worldX = TileMath::unwrapWorldX(world.x(), (referenceX * pixelMeters) - halfWorld);
    return QPointF((worldX + halfWorld) / pixelMeters, (halfWorld - world.y()) / pixelMeters);
}

TerrainBlock::TerrainBlock(const QRect& tileRect, const QHash<TerrainTile::Key, TerrainTile>& tiles)
    : _tilesByKey(tiles)
    , _tileRect(tileRect)
{
    _tiles.reserve(static_cast<qsizetype>(tileRect.width()) * tileRect.height());
    for (int row = tileRect.top(); row <= tileRect.bottom(); row++) {
        for (int column = tileRect.left(); column <= tileRect.right(); column++) {
            const std::optional<TerrainTile::Key> key = keyFor(column, row);
            const auto tile = key ? tiles.constFind(*key) : tiles.constEnd();
            _tiles.append((tile != tiles.constEnd()) ? std::optional<TerrainTile>(*tile) : std::nullopt);
        }
    }
}

void TerrainBlock::loadObstacles(const QString& folder, const IsCancelled& isCancelled)
{
    _obstacles.fill(QImage(), _tiles.count());
    const QDir directory(folder);
    QFile manifest(directory.filePath(QStringLiteral("coverage.json")));
    constexpr qint64 kMaxFileBytes = 1024LL * 1024;
    if (!directory.isAbsolute() || !manifest.open(QIODevice::ReadOnly) || manifest.size() > kMaxFileBytes) {
        return;
    }
    const QJsonObject coverage = QJsonDocument::fromJson(manifest.read(kMaxFileBytes)).object();
    if (coverage.value(QStringLiteral("format")).toString() != QStringLiteral("qgc-sight-rgba-v1") || coverage.value(QStringLiteral("zoom")).toInt() != TerrainTile::kZoom) {
        return;
    }
    const QJsonObject checksums = coverage.value(QStringLiteral("tiles")).toObject();

    for (qsizetype i = 0; i < _tiles.count(); ++i) {
        if (isCancelled()) {
            return;
        }
        if (!_tiles[i]) {
            continue;
        }
        const int row = _tileRect.top() + static_cast<int>(i / _tileRect.width());
        const int column = _tileRect.left() + static_cast<int>(i % _tileRect.width());
        const auto key = keyFor(column, row);
        if (!key) {
            continue;
        }
        const QString name = QStringLiteral("%1/%2/%3.png").arg(TerrainTile::kZoom).arg(key->x).arg(key->y);
        const QByteArray expected = checksums.value(name).toString().toLatin1();
        QFile file(directory.filePath(name));
        if (expected.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > kMaxFileBytes) {
            continue;
        }
        const QByteArray bytes = file.read(kMaxFileBytes);
        if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != expected) {
            continue;
        }

        // Check dimensions before decoding. A missing alpha channel must not turn unknown pixels into open ground.
        QBuffer buffer;
        buffer.setData(bytes);
        (void) buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "PNG");
        reader.setAutoDetectImageFormat(false);
        if (reader.size() != QSize(kTilePixels, kTilePixels)) {
            continue;
        }
        const QImage image = reader.read();
        if (image.hasAlphaChannel() && image.depth() == 32) {
            _obstacles[i] = image.convertToFormat(QImage::Format_RGBA8888);
        }
    }
}

double TerrainBlock::sightHeight(const QPointF& pixel, Surface surface) const
{
    if (_obstacles.isEmpty()) {
        return heightAt(pixel);
    }

    // No edge clamping for partial coverage. Every pixel along the ray must have both inputs.
    const QPointF position = pixel - QPointF(0.5, 0.5);
    const int x = qFloor(position.x());
    const int y = qFloor(position.y());
    const double north = fastLerp(heightAtPixel(x, y, surface), heightAtPixel(x + 1, y, surface), position.x() - x);
    const double south = fastLerp(heightAtPixel(x, y + 1, surface), heightAtPixel(x + 1, y + 1, surface), position.x() - x);
    return fastLerp(north, south, position.y() - y);
}

std::optional<TerrainTile::Key> TerrainBlock::keyFor(int column, int row)
{
    const TileMath::TileKey key = TileMath::canonicalKey({.x = column, .y = row, .zoom = TerrainTile::kZoom});
    return TileMath::isValidKey(key) ? std::optional(TerrainTile::Key{.x = key.x, .y = key.y}) : std::nullopt;
}

double TerrainBlock::heightAt(const QPointF& pixel) const
{
    const double xInWorld = pixel.x() - (std::floor(pixel.x() / kWorldPixels) * kWorldPixels);
    return TerrainSample::atPixel(xInWorld, pixel.y()).height([this](const TerrainTile::Key& key) {
        const auto tile = _tilesByKey.constFind(key);
        return (tile == _tilesByKey.constEnd()) ? nullptr : &tile.value();
    });
}

std::optional<TileSelection> tilesForSightFloors(const Observer& observer, const QList<QGeoCoordinate>& path)
{
    const std::optional<QPointF> eye = pixelFor(observer.coordinate);
    if (!eye) {
        return std::nullopt;
    }
    QList<QPointF> ends;
    ends.reserve(path.count());
    QRectF bounds(*eye, QSizeF(1, 1));
    for (const QGeoCoordinate& point : path) {
        if (const std::optional<QPointF> end = pixelFor(point, eye->x())) {
            ends.append(*end);
            bounds |= QRectF(*end, QSizeF(1, 1));
        }
    }
    if (ends.isEmpty()) {
        return std::nullopt;
    }

    TileSelection selection;
    selection.tileRect = tileRectFor(bounds.adjusted(-2, -2, 2, 2).toAlignedRect());
    const int columns = selection.tileRect.width();
    // Most tiles are met on many of the lines, and a flag is found faster than a key
    std::vector<bool> selected(static_cast<size_t>(columns) * selection.tileRect.height());
    for (const QPointF& end : std::as_const(ends)) {
        forEachTileUnder(*eye, end, [&](int column, int row) {
            const size_t index = (static_cast<size_t>(row - selection.tileRect.top()) * columns) + (column - selection.tileRect.left());
            const std::optional<TerrainTile::Key> key = selected[index] ? std::nullopt : TerrainBlock::keyFor(column, row);
            if (key) {
                selected[index] = true;
                (void) selection.keys.insert(*key);
            }
        });
        if (selection.keys.count() > kMaxTiles) {
            break;
        }
    }
    return selection;
}

QList<double> sightFloors(const TerrainBlock& block, const Observer& observer, const QList<QGeoCoordinate>& path, const IsCancelled& isCancelled)
{
    const std::optional<QPointF> eye = pixelFor(observer.coordinate, block.middleX());
    const double eyeAltitude = eye ? (block.sightHeight(*eye, TerrainBlock::Surface::ObserverGround) + observer.height) : qQNaN();

    QList<double> floors;
    floors.reserve(path.count());
    for (const QGeoCoordinate& point : path) {
        if (isCancelled()) {
            return {};
        }
        const std::optional<QPointF> end = eye ? pixelFor(point, eye->x()) : std::nullopt;
        if (!end) {
            floors.append(qQNaN());
            continue;
        }
        const QPointF line = *end - *eye;
        const double distance = std::hypot(line.x(), line.y()) * metersPerPixel((observer.coordinate.latitude() + point.latitude()) / 2.0);
        floors.append(sightFloor(block, *eye, eyeAltitude, *end, distance));
    }
    return floors;
}

}  // namespace TerrainSight
