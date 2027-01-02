#pragma once

#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QVarLengthArray>
#include <QtCore/QtMinMax>
#include <QtCore/QtNumeric>

class QGeoCoordinate;
class QImage;

/// A decoded QGC terrain tile (QGCTerrainElevationProvider) of the highest zoom: 256 x 256
/// heights in meters, each the height at the center of its pixel.
class TerrainTile
{
public:
    /// Slippy tile x and y at kZoom
    struct Key
    {
        int x = 0;
        int y = 0;

        bool operator==(const Key& other) const = default;
    };

    static constexpr int kZoom = 13;
    static constexpr int kSizePixels = 256;
    static constexpr int kTilesPerSide = 1 << kZoom;

    /// @return nothing if @a png is not a terrarium tile of kSizePixels square
    static std::optional<TerrainTile> fromPng(const QByteArray& png);

    /// @return nothing if @a image is not kSizePixels square
    static std::optional<TerrainTile> fromImage(const QImage& image);

    /// @param px column from the west edge, @param py row from the north edge
    double heightAt(int px, int py) const { return _heights[(py * kSizePixels) + px]; }

private:
    QList<float> _heights;  ///< row-major from the north-west corner
};

size_t qHash(const TerrainTile::Key& key, size_t seed = 0) noexcept;

/// Where a coordinate lies among the pixels of the QGC terrain tiles, and its height from them:
/// bilinear between the centers of the four pixels around it, which is how the generator of the
/// tiles defines the height between pixels (tools/terrain).
///
/// Within half a pixel of a tile edge some of the four pixels belong to the neighboring tile.
/// That tile is used if it is there. If not, the height is taken from the nearest pixels of the
/// coordinate's own tile instead, which is off by at most the height difference across half a
/// pixel: a tile at the edge of an offline tile set still answers for all of its area.
class TerrainSample
{
public:
    /// The tiles end at this latitude, north and south: the limit of Web Mercator
    static constexpr double kMaxLatitude = 85.0511287798066;

    /// @return nothing if @a coordinate is invalid or beyond kMaxLatitude
    static std::optional<TerrainSample> at(const QGeoCoordinate& coordinate);

    /// @param x and @param y in pixels of the whole world from its north-west corner
    static TerrainSample atPixel(double x, double y);

    /// The tile the coordinate lies in
    TerrainTile::Key tile() const { return _tile; }

    /// The other tiles that hold one of the four pixels
    QVarLengthArray<TerrainTile::Key, 3> neighborTiles() const;

    /// @param tileAt returns the tile of a key, or nullptr if it is not there
    /// @return NaN if tile() is not there
    template <typename TileAt>
    double height(TileAt tileAt) const
    {
        const TerrainTile* const own = tileAt(_tile);
        if (!own) {
            return qQNaN();
        }

        const auto heightAtPixel = [this, own, &tileAt](int px, int py) {
            const int dx = _tileOffset(px);
            const int dy = _tileOffset(py);
            if ((dx != 0) || (dy != 0)) {
                const std::optional<TerrainTile::Key> key = _neighbor(dx, dy);
                const TerrainTile* const neighbor = key ? tileAt(*key) : nullptr;
                if (neighbor) {
                    return neighbor->heightAt(px - (dx * TerrainTile::kSizePixels), py - (dy * TerrainTile::kSizePixels));
                }
                px = qBound(0, px, TerrainTile::kSizePixels - 1);
                py = qBound(0, py, TerrainTile::kSizePixels - 1);
            }
            return own->heightAt(px, py);
        };

        const double north = (heightAtPixel(_px, _py) * (1.0 - _fx)) + (heightAtPixel(_px + 1, _py) * _fx);
        const double south = (heightAtPixel(_px, _py + 1) * (1.0 - _fx)) + (heightAtPixel(_px + 1, _py + 1) * _fx);
        return (north * (1.0 - _fy)) + (south * _fy);
    }

private:
    /// -1, 0 or 1: the tile a pixel index of tile() falls in, counted from tile()
    static int _tileOffset(int pixel) { return (pixel < 0) ? -1 : ((pixel >= TerrainTile::kSizePixels) ? 1 : 0); }

    /// The tile @a dx east and @a dy south of tile(). Columns wrap at the antimeridian; there is
    /// no tile beyond the northernmost and southernmost rows.
    std::optional<TerrainTile::Key> _neighbor(int dx, int dy) const;

    TerrainTile::Key _tile;
    int _px = 0;     ///< north-west pixel of the four, as a pixel of tile(): -1 to kSizePixels - 1
    int _py = 0;
    double _fx = 0;  ///< how far east the coordinate is from that pixel's center, in pixels: 0 to 1
    double _fy = 0;  ///< how far south
};
