#pragma once

#include "MapProvider.h"

class QImage;

class ElevationProvider : public MapProvider
{
protected:
    ElevationProvider(const QString& mapName, const QString& referrer, const QString& imageFormat, quint32 averageSize, MapProvider::MapStyle mapType)
        : MapProvider(mapName, referrer, imageFormat, averageSize, mapType)
    {}

public:
    bool isElevationProvider() const final { return true; }
    virtual QByteArray serialize(const QByteArray& image) const = 0;
};

/// \brief QGC's own terrain pyramid: Copernicus GLO-30 (GLO-90 where GLO-30 has no cell) as
/// terrarium PNG tiles, zooms 0-13, built by tools/terrain (see its README).
/// The tiles are updated in place when the generator is fixed. tilejson.json carries the data
/// version, which TerrainDataMonitor follows to discard cached tiles that were replaced.
/// Standard slippy z/x/y tiles; height = (R*256 + G + B/256) - 32768 meters.
/// GeoMap renders from it, terrain heights are read from its highest zoom (TerrainElevation), and
/// the elevation of an offline tile set is this provider's tiles at every zoom.
class QGCTerrainElevationProvider : public ElevationProvider
{
public:
    QGCTerrainElevationProvider()
        : ElevationProvider(kProviderKey, kProviderURL, QStringLiteral("png"), kAvgElevSize, MapProvider::TerrainMap)
    {}

    /// Tiles are stored as-is: the terrarium PNG is already the cache format. A body that does not
    /// decode to a tile, such as the sign-in page of a captive portal or a truncated transfer, is
    /// refused: nothing could use it.
    QByteArray serialize(const QByteArray& image) const final;

    /// @a body decoded as an image: null unless it is a PNG of kTileSizePixels square, which is
    /// all the provider serves. The one check of whether a body is a tile.
    static QImage decodeTileImage(const QByteArray& body);

    /// The height in meters encoded in one pixel of the tiles (terrarium encoding)
    static constexpr double terrariumHeight(int r, int g, int b) { return (r * 256.0) + g + (b / 256.0) - 32768.0; }

    bool hasDataVersion() const final { return true; }
    int maximumZoom() const final { return kMaxZoom; }
    /// The short form. The user guide has the notice in full (docs/en/qgc-user-guide/fly_view/geoview.md).
    QString attribution() const final { return QStringLiteral("Terrain: Copernicus DEM © DLR e.V., © Airbus Defence and Space GmbH"); }

    static constexpr const char* kProviderKey = "QGC Terrain";
    static constexpr const char* kProviderURL = "https://terrain.assets.qgroundcontrol.com";
    static constexpr const char* kTileJsonURL = "https://terrain.assets.qgroundcontrol.com/tilejson.json";
    static constexpr int kMaxZoom = 13;
    static constexpr int kTileSizePixels = 256;
    /// Mean tile size of an offline tile set over land: zoom 13 tiles averaged 45 KB at 60 places
    /// worldwide, and the lower zooms are larger. The mean of the whole pyramid is a quarter of
    /// that, most of its tiles being sea tiles of 757 bytes.
    static constexpr quint32 kAvgElevSize = 48000;

private:
    QString _getURL(int x, int y, int zoom) const final;
};
