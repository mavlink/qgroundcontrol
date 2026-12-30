#pragma once

#include "MapProvider.h"

class EsriMapProvider : public MapProvider
{
protected:
    /// @param suppliers those that the map service names for the whole map
    EsriMapProvider(const QString& mapName, const QString& mapTypeId, quint32 averageSize, MapProvider::MapStyle mapType, const QString& suppliers)
        : MapProvider(mapName, QStringLiteral(""), QStringLiteral(""), averageSize, mapType)
        , _mapTypeId(mapTypeId)
        , _suppliers(suppliers)
    {}

public:
    Fact* tokenSetting() const final;
    QByteArray getToken() const final;
    bool isNoTileImage(QByteArrayView image) const final;
    QString attribution() const final { return attributionOf({_suppliers}); }
    QUrl supplierListUrl() const override;
    QString attributionOf(const QStringList& suppliers) const final;

private:
    QString _getURL(int x, int y, int zoom) const final;

    const QString _mapTypeId;
    const QString _suppliers;
    const QString _mapUrl = QStringLiteral("https://services.arcgisonline.com/ArcGIS/rest/services/%1/MapServer/tile/%2/%3/%4");
};

class EsriWorldStreetMapProvider : public EsriMapProvider
{
public:
    EsriWorldStreetMapProvider()
        : EsriMapProvider(QStringLiteral("Esri World Street"), QStringLiteral("World_Street_Map"), QGC_AVERAGE_TILE_SIZE, MapProvider::StreetMap,
                          QStringLiteral("Esri, HERE, Garmin, USGS, Intermap, INCREMENT P, NRCan, Esri Japan, METI, Esri China (Hong Kong), Esri Korea, Esri (Thailand), "
                                         "NGCC, © OpenStreetMap contributors, and the GIS User Community"))
    {}
};

class EsriWorldSatelliteMapProvider : public EsriMapProvider
{
public:
    EsriWorldSatelliteMapProvider()
        : EsriMapProvider(QStringLiteral("Esri World Satellite"), QStringLiteral("World_Imagery"), QGC_AVERAGE_TILE_SIZE, MapProvider::SatelliteMapDay,
                          QStringLiteral("Esri, Vantor, Earthstar Geographics, and the GIS User Community"))
    {}
};

class EsriTerrainMapProvider : public EsriMapProvider
{
public:
    EsriTerrainMapProvider()
        : EsriMapProvider(QStringLiteral("Esri Terrain"), QStringLiteral("World_Terrain_Base"), QGC_AVERAGE_TILE_SIZE, MapProvider::TerrainMap, QStringLiteral("Esri, USGS, NOAA"))
    {}

    /// Esri has no list for this one
    QUrl supplierListUrl() const final { return QUrl(); }
};
