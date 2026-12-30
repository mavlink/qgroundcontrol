#pragma once

#include "MapProvider.h"

class CustomURLMapProvider : public MapProvider
{
public:
    CustomURLMapProvider()
        : MapProvider(QStringLiteral("CustomURL Custom"), QStringLiteral(""), QStringLiteral(""), QGC_AVERAGE_TILE_SIZE, MapProvider::CustomMap)
    {}

    QList<Fact*> sourceSettings() const final;
    bool isConfigured() const final;

private:
    QString _getURL(int x, int y, int zoom) const final;
};

/// The map of the tiles that were imported from MBTiles files (QGCTileCacheDatabase::importMBTiles)
class ImportedMapProvider : public MapProvider
{
public:
    static constexpr const char* kProviderKey = "MBTiles Imported";

    ImportedMapProvider()
        : MapProvider(QString::fromLatin1(kProviderKey), QString(), QString())
    {}

    bool hasServer() const final { return false; }

private:
    QString _getURL(int, int, int) const final { return QString(); }
};

class CyberJapanMapProvider : public MapProvider
{
protected:
    CyberJapanMapProvider(const QString& mapName, const QString& mapTypeId, const QString& imageFormat, int maximumZoom)
        : MapProvider(mapName, QStringLiteral("https://cyberjapandata.gsi.go.jp/xyz/std"), imageFormat, QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
        , _mapTypeId(mapTypeId)
        , _maximumZoom(maximumZoom)
    {}

public:
    int maximumZoom() const final { return _maximumZoom; }
    QString attribution() const final { return QStringLiteral("Source: Geospatial Information Authority of Japan"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapTypeId;
    const int _maximumZoom;
    const QString _mapUrl = QStringLiteral("https://cyberjapandata.gsi.go.jp/xyz/%1/%2/%3/%4.%5");
};

class JapanStdMapProvider : public CyberJapanMapProvider
{
public:
    JapanStdMapProvider()
        : CyberJapanMapProvider(QStringLiteral("Japan-GSI Contour"), QStringLiteral("std"), QStringLiteral("png"), 18)
    {}
};

class JapanSeamlessMapProvider : public CyberJapanMapProvider
{
public:
    JapanSeamlessMapProvider()
        : CyberJapanMapProvider(QStringLiteral("Japan-GSI Seamless"), QStringLiteral("seamlessphoto"), QStringLiteral("jpg"), 18)
    {}
};

class JapanAnaglyphMapProvider : public CyberJapanMapProvider
{
public:
    JapanAnaglyphMapProvider()
        : CyberJapanMapProvider(QStringLiteral("Japan-GSI Anaglyph"), QStringLiteral("anaglyphmap_color"), QStringLiteral("png"), 16)
    {}
};

class JapanSlopeMapProvider : public CyberJapanMapProvider
{
public:
    JapanSlopeMapProvider()
        : CyberJapanMapProvider(QStringLiteral("Japan-GSI Slope"), QStringLiteral("slopemap"), QStringLiteral("png"), 15)
    {}
};

class JapanReliefMapProvider : public CyberJapanMapProvider
{
public:
    JapanReliefMapProvider()
        : CyberJapanMapProvider(QStringLiteral("Japan-GSI Relief"), QStringLiteral("relief"), QStringLiteral("png"), 15)
    {}
};

class LINZBasemapMapProvider : public MapProvider
{
public:
    LINZBasemapMapProvider()
        : MapProvider(QStringLiteral("LINZ Basemap"), QStringLiteral("https://basemaps.linz.govt.nz/v1/tiles/aerial"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE,
                      MapProvider::SatelliteMapDay)
    {}

    QString attribution() const final { return QStringLiteral("© LINZ CC BY 4.0 © Imagery Basemap contributors"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://basemaps.linz.govt.nz/v1/tiles/aerial/EPSG:3857/%1/%2/%3.%4?api=d01ev80nqcjxddfvc6amyvkk1ka");
};

class OpenAIPMapProvider : public MapProvider
{
public:
    OpenAIPMapProvider()
        : MapProvider(QStringLiteral("OpenAIP"), QStringLiteral("https://www.openaip.net"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::CustomMap)
    {}

    QString attribution() const final { return QStringLiteral("© openAIP (CC BY-NC 4.0)"); }
    Fact* tokenSetting() const final;

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://api.tiles.openaip.net/api/data/openaip/%1/%2/%3.png");
};

/// The tile usage policy (https://operations.osmfoundation.org/policies/tiles/) asks for HTTPS and for the name of the
/// application. A request that poses as a browser, or as one of openstreetmap.org, gets a picture of a refusal. The
/// policy forbids downloading tiles for offline use, and blocks applications that do.
class OpenStreetMapProvider : public MapProvider
{
public:
    OpenStreetMapProvider()
        : MapProvider(QStringLiteral("OpenStreetMap"), QString(), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
    {}

    int maximumZoom() const final { return 19; }
    const char* userAgent() const final { return "QGroundControl"; }
    bool allowsOfflineDownload() const final { return false; }
    bool isRefusalImage(QByteArrayView image) const final;
    QString attribution() const final { return QStringLiteral("© OpenStreetMap contributors"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png");
};

/// https://opentopomap.org/about allows apps to use the tiles, with this credit, but asks not to download them in bulk
class OpenTopoMapProvider : public MapProvider
{
public:
    OpenTopoMapProvider()
        : MapProvider(QStringLiteral("OpenTopoMap"), QString(), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::TerrainMap)
    {}

    /// Deeper tiles are blank pictures
    int maximumZoom() const final { return 17; }
    const char* userAgent() const final { return "QGroundControl"; }
    bool allowsOfflineDownload() const final { return false; }
    QString attribution() const final { return QStringLiteral("© OpenStreetMap contributors, SRTM | © OpenTopoMap (CC-BY-SA)"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://tile.opentopomap.org/%1/%2/%3.png");
};

/// Topographic map of New South Wales, Australia
class NSWTopoMapProvider : public MapProvider
{
public:
    NSWTopoMapProvider()
        : MapProvider(QStringLiteral("NSW Topo"), QString(), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::TerrainMap)
    {}

    int maximumZoom() const final { return 16; }
    const char* userAgent() const final { return "QGroundControl"; }
    /// The terms of the server do not say that its tiles may be downloaded in bulk
    bool allowsOfflineDownload() const final { return false; }
    QString attribution() const final { return QStringLiteral("© State of New South Wales (Spatial Services) CC BY 4.0"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://maps.six.nsw.gov.au/arcgis/rest/services/public/NSW_Topo_Map/MapServer/tile/%1/%2/%3");
};

class StatkartMapProvider : public MapProvider
{
protected:
    StatkartMapProvider(const QString& mapName, const QString& mapTypeId)
        : MapProvider(mapName, QStringLiteral("https://norgeskart.no/"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
        , _mapTypeId(mapTypeId)
    {}

public:
    int maximumZoom() const final { return 18; }
    QString attribution() const final { return QStringLiteral("© Kartverket"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapTypeId;
    const QString _mapUrl = QStringLiteral("https://cache.kartverket.no/v1/wmts/1.0.0/%1/default/webmercator/%2/%3/%4.png");
};

class StatkartTopoMapProvider : public StatkartMapProvider
{
public:
    StatkartTopoMapProvider()
        : StatkartMapProvider(QStringLiteral("Statkart Topo"), QStringLiteral("topo"))
    {}
};

class StatkartBaseMapProvider : public StatkartMapProvider
{
public:
    StatkartBaseMapProvider()
        : StatkartMapProvider(QStringLiteral("Statkart Basemap"), QStringLiteral("topo"))
    {}
};

class SvalbardMapProvider : public MapProvider
{
public:
    SvalbardMapProvider()
        : MapProvider(QStringLiteral("Svalbard Topo"), QStringLiteral("https://www.npolar.no/"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
    {}

    int maximumZoom() const final { return 15; }
    QString attribution() const final { return QStringLiteral("© Norwegian Polar Institute"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral(
        "https://geodata.npolar.no/arcgis/rest/services/Basisdata/NP_Basiskart_Svalbard_WMTS_3857/MapServer/WMTS/tile/1.0.0/Basisdata_NP_Basiskart_Svalbard_WMTS_3857/default/"
        "default028mm/%1/%2/%3");
};

class EniroMapProvider : public MapProvider
{
public:
    EniroMapProvider()
        : MapProvider(QStringLiteral("Eniro Topo"), QStringLiteral("https://www.eniro.se/"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
    {}

    int maximumZoom() const final { return 20; }
    QString attribution() const final { return QStringLiteral("© Eniro"); }

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapUrl = QStringLiteral("https://map.eniro.com/geowebcache/service/tms1.0.0/map/%1/%2/%3.%4");
};

class VWorldMapProvider : public MapProvider
{
protected:
    VWorldMapProvider(const QString& mapName, const QString& mapTypeId, const QString& imageFormat, quint32 averageSize, MapProvider::MapStyle mapStyle)
        : MapProvider(mapName, QStringLiteral("www.vworld.kr"), imageFormat, averageSize, mapStyle)
        , _mapTypeId(mapTypeId)
    {}

public:
    int maximumZoom() const final { return 19; }
    QString attribution() const final { return QStringLiteral("© VWorld"); }
    Fact* tokenSetting() const final;
    bool isConfigured() const final;

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapTypeId;
    const QString _mapUrl = QStringLiteral("http://api.vworld.kr/req/wmts/1.0.0/%1/%2/%3/%4/%5.%6");
};

class VWorldStreetMapProvider : public VWorldMapProvider
{
public:
    VWorldStreetMapProvider()
        : VWorldMapProvider(QStringLiteral("VWorld Street Map"), QStringLiteral("Base"), QStringLiteral("png"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap)
    {}
};

class VWorldSatMapProvider : public VWorldMapProvider
{
public:
    VWorldSatMapProvider()
        : VWorldMapProvider(QStringLiteral("VWorld Satellite Map"), QStringLiteral("Satellite"), QStringLiteral("jpeg"), QGC_AVERAGE_TILE_SIZE, MapProvider::SatelliteMapDay)
    {}
};
