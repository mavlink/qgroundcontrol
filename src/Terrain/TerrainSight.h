#pragma once

#include <functional>
#include <optional>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRect>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QtNumeric>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>

#include "TerrainTile.h"

/// What the terrain hides of a flight path from an observer on the ground.
///
/// Altitudes and heights are meters above mean sea level, heights being those of the QGC terrain tiles. The tiles hold
/// the surface with its woods and large buildings, but not single trees and small buildings. An observer in a wood is
/// taken to stand on top of it unless an offline layer supplies a ground correction and separate canopy and roof heights.
///
/// The earth curves away with 4/3 of its radius, the usual allowance for the refraction of radio waves near the ground
/// (ITU-R P.530). Light bends less, which makes a difference of about 1 m at 10 km. A line of sight is taken as straight
/// and of even scale on the map. Over 20 km at 47 degrees of latitude that puts it up to 8 m to the side, and the lowest
/// altitude in sight up to 0.2% of its height over the eye too high or too low. Both grow with the distance and towards
/// the poles.
///
/// The functions keep no state and can run on any thread.
namespace TerrainSight {

using IsCancelled = std::function<bool()>;

struct Observer
{
    QGeoCoordinate coordinate;  ///< on the ground: the altitude is not used
    double height = 0;          ///< of the eyes or the antenna, meters above the terrain
};

/// Pixels of the terrain tiles along each side of the world
constexpr int kWorldPixels = TerrainTile::kTilesPerSide * TerrainTile::kSizePixels;

/// Positions on the ground are pixels of the terrain tiles from the north-west corner of the world: x east, y south.
/// The world repeats east-west, so a path over the antimeridian goes on beyond its edge.
/// @param referenceX which copy of the coordinate is wanted: the one nearest to this x. By default the one in the
///        world itself.
/// @return nothing for a coordinate that is invalid or beyond the latitude of the tiles
std::optional<QPointF> pixelFor(const QGeoCoordinate& coordinate, double referenceX = kWorldPixels / 2.0);

/// Terrain tiles side by side, to read heights across them. A tile shares its heights, so this costs no copy of them.
class TerrainBlock
{
public:
    /// @param tileRect the columns and rows of the block. Columns may lie beyond those of the world, as pixels may.
    /// @param tiles those of the block that are there, by their key in the world
    TerrainBlock(const QRect& tileRect, const QHash<TerrainTile::Key, TerrainTile>& tiles);

    /// Add local canopy and building heights to this check only. Reads from disk, so call on a worker thread.
    /// Missing tiles or pixels remain unknown. The terrain used for flight altitudes stays unchanged.
    void loadObstacles(const QString& folder, const IsCancelled& isCancelled);

    /// The key in the world of the tile at a column and row of a block. Nothing north and south of the tiles.
    static std::optional<TerrainTile::Key> keyFor(int column, int row);

    /// The x in the middle of the block, by which pixelFor finds the copy of the world that the block lies in
    double middleX() const { return (_tileRect.left() + (_tileRect.width() / 2.0)) * TerrainTile::kSizePixels; }

    /// As TerrainSample reads a height
    /// @return NaN where there is no tile
    double heightAt(const QPointF& pixel) const;

    enum class Surface
    {
        Obstructions,
        ObserverGround
    };
    double sightHeight(const QPointF& pixel, Surface surface) const;

    /// @return NaN where terrain or required obstacle data is missing
    double heightAtPixel(int px, int py, Surface surface = Surface::Obstructions) const
    {
        // A shift rounds down for the pixels west of the world too
        static_assert(TerrainTile::kSizePixels == (1 << 8));
        const int column = (px >> 8) - _tileRect.left();
        const int row = (py >> 8) - _tileRect.top();
        if ((column < 0) || (column >= _tileRect.width()) || (row < 0) || (row >= _tileRect.height())) {
            return qQNaN();
        }
        const qsizetype index = (static_cast<qsizetype>(row) * _tileRect.width()) + column;
        const std::optional<TerrainTile>& tile = _tiles[index];
        if (!tile) {
            return qQNaN();
        }
        const int x = px & (TerrainTile::kSizePixels - 1);
        const int y = py & (TerrainTile::kSizePixels - 1);
        const double terrain = tile->heightAt(x, y);
        if (_obstacles.isEmpty()) {
            return terrain;
        }

        const QImage& layer = _obstacles[index];
        if (layer.isNull()) {
            return qQNaN();
        }
        const uchar* const rgba = layer.constScanLine(y) + (4 * static_cast<qsizetype>(x));
        if (rgba[3] != 255) {
            return qQNaN();
        }
        // The terrain already includes some canopy. Remove that contribution before adding either height above ground.
        const double ground = terrain - rgba[2];
        return surface == Surface::ObserverGround ? ground : qMax(terrain, ground + qMax(rgba[0], rgba[1]));
    }

private:
    QHash<TerrainTile::Key, TerrainTile> _tilesByKey;
    QRect _tileRect;
    QList<QImage> _obstacles;                  ///< same order as _tiles, empty when disabled
    QList<std::optional<TerrainTile>> _tiles;  ///< the same tiles, row-major from the north-west corner: found faster
};

/// Tiles that one check may take at most: about 50 MB of heights
constexpr int kMaxTiles = 200;

/// The columns and rows that hold the tiles between an observer and a path, and which of them are needed
struct TileSelection
{
    QRect tileRect;
    QSet<TerrainTile::Key> keys;  ///< if more than kMaxTiles are needed, only so many that this shows
};

/// The tiles that sightFloors reads. Points of the path that are not over the tiles are left out.
/// @return nothing if the observer is not over the tiles, or no point is
std::optional<TileSelection> tilesForSightFloors(const Observer& observer, const QList<QGeoCoordinate>& path);

/// For each point of the path the lowest altitude at which the observer sees it, whatever its own altitude is: below
/// that, terrain is in the way. Never below the terrain under the point. NaN where terrain on the way is not known.
/// @param isCancelled asked for each point. The result is empty once it answers true.
QList<double> sightFloors(const TerrainBlock& block, const Observer& observer, const QList<QGeoCoordinate>& path, const IsCancelled& isCancelled);

}  // namespace TerrainSight
