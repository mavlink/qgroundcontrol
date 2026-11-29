#pragma once

#include "MapProvider.h"

class ElevationProvider : public MapProvider
{
protected:
    ElevationProvider(const QString &mapName, const QString &referrer, const QString &imageFormat, quint32 averageSize,
                      MapProvider::MapStyle mapType)
        : MapProvider(
            mapName,
            referrer,
            imageFormat,
            averageSize,
            mapType) {}

public:
    bool isElevationProvider() const final { return true; }
    virtual QByteArray serialize(const QByteArray &image) const = 0;
};

/// \brief https://spacedata.copernicus.eu/collections/copernicus-digital-elevation-model
///
class CopernicusElevationProvider : public ElevationProvider
{
public:
    CopernicusElevationProvider()
        : ElevationProvider(
            kProviderKey,
            kProviderURL,
            QStringLiteral("bin"),
            kAvgElevSize,
            MapProvider::TerrainMap) {}

    int long2tileX(double lon, int z) const final;
    int lat2tileY(double lat, int z) const final;

    QGCTileSet getTileCount(int zoom, double topleftLon,
                            double topleftLat, double bottomRightLon,
                            double bottomRightLat) const final;

    QByteArray serialize(const QByteArray &image) const final;

    static constexpr const char *kProviderKey = "Copernicus";
    static constexpr const char *kProviderNotice = "© Airbus Defence and Space GmbH";
    static constexpr const char *kProviderURL = "https://terrain-ce.suite.auterion.com";
    static constexpr quint32 kAvgElevSize = 2786;

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QString(kProviderURL) + QStringLiteral("/api/v1/carpet?points=%1,%2,%3,%4");
};

/// \brief QGC's own terrain pyramid: Copernicus GLO-30 (GLO-90 where GLO-30 has no cell) as
/// terrarium PNG tiles, zooms 0-13, built by tools/terrain (see its README).
/// The tiles are updated in place when the generator is fixed. tilejson.json carries the data
/// version, which TerrainDataMonitor follows to discard cached tiles that were replaced.
/// Standard slippy z/x/y tiles; height = (R*256 + G + B/256) - 32768 meters.
/// GeoMap renders from it. Not user selectable: the shared terrain pipeline cannot decode
/// terrarium tiles yet.
class QGCTerrainElevationProvider : public ElevationProvider
{
public:
    QGCTerrainElevationProvider()
        : ElevationProvider(kProviderKey, kProviderURL, QStringLiteral("png"), kAvgElevSize, MapProvider::TerrainMap)
    {}

    /// Tiles are stored as-is: the terrarium PNG is already the cache format
    QByteArray serialize(const QByteArray& image) const final { return image; }

    bool isUserSelectable() const final { return false; }

    bool hasDataVersion() const final { return true; }

    static constexpr const char* kProviderKey = "QGC Terrain";
    static constexpr const char* kProviderURL = "https://terrain.assets.qgroundcontrol.com";
    static constexpr const char* kTileJsonURL = "https://terrain.assets.qgroundcontrol.com/tilejson.json";
    static constexpr int kMaxZoom = 13;
    /// Mean tile size of the published pyramid, its sea tiles included
    static constexpr quint32 kAvgElevSize = 12300;

private:
    QString _getURL(int x, int y, int zoom) const final;
};
