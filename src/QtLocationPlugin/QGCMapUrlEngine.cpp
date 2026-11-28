#include "QGCMapUrlEngine.h"

#include "QGCTileSet.h"

#include <QtCore/QtMinMax>
#include <QtCore/QUrl>

#include "BingMapProvider.h"
#include "ElevationMapProvider.h"
#include "EsriMapProvider.h"
#include "GenericMapProvider.h"
#include "GoogleMapProvider.h"
#include "MapboxMapProvider.h"
#include "TianDiTuProvider.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(QGCMapUrlEngineLog, "QtLocationPlugin.QGCMapUrlEngine")

// clang-format off: one provider per line
const QList<SharedMapProvider> UrlFactory::_providers = {
#ifndef QGC_NO_GOOGLE_MAPS
    std::make_shared<GoogleStreetMapProvider>(),
    std::make_shared<GoogleSatelliteMapProvider>(),
    std::make_shared<GoogleTerrainMapProvider>(),
    std::make_shared<GoogleHybridMapProvider>(),
    std::make_shared<GoogleLabelsMapProvider>(),
#endif
    std::make_shared<BingRoadMapProvider>(),
    std::make_shared<BingSatelliteMapProvider>(),
    std::make_shared<BingHybridMapProvider>(),

    std::make_shared<TianDiTuRoadProvider>(),
    std::make_shared<TianDiTuSatelliteProvider>(),
    std::make_shared<StatkartTopoMapProvider>(),
    std::make_shared<StatkartBaseMapProvider>(),
    std::make_shared<SvalbardMapProvider>(),

    std::make_shared<EniroMapProvider>(),

    std::make_shared<EsriWorldStreetMapProvider>(),
    std::make_shared<EsriWorldSatelliteMapProvider>(),
    std::make_shared<EsriTerrainMapProvider>(),

    std::make_shared<MapboxStreetMapProvider>(),
    std::make_shared<MapboxLightMapProvider>(),
    std::make_shared<MapboxDarkMapProvider>(),
    std::make_shared<MapboxSatelliteMapProvider>(),
    std::make_shared<MapboxHybridMapProvider>(),
    std::make_shared<MapboxStreetsBasicMapProvider>(),
    std::make_shared<MapboxOutdoorsMapProvider>(),
    std::make_shared<MapboxBrightMapProvider>(),
    std::make_shared<MapboxCustomMapProvider>(),

    std::make_shared<MapQuestMapMapProvider>(),
    std::make_shared<MapQuestSatMapProvider>(),

    std::make_shared<VWorldStreetMapProvider>(),
    std::make_shared<VWorldSatMapProvider>(),

    std::make_shared<JapanStdMapProvider>(),
    std::make_shared<JapanSeamlessMapProvider>(),
    std::make_shared<JapanAnaglyphMapProvider>(),
    std::make_shared<JapanSlopeMapProvider>(),
    std::make_shared<JapanReliefMapProvider>(),

    std::make_shared<LINZBasemapMapProvider>(),

    std::make_shared<OpenStreetMapProvider>(),

    std::make_shared<OpenAIPMapProvider>(),

    std::make_shared<CustomURLMapProvider>(),

    std::make_shared<CopernicusElevationProvider>(),
    std::make_shared<TerrariumElevationProvider>(),

    // Append new providers here. A provider's map id is its position in this list and the tile
    // cache stores it with each tile, so inserting one earlier would relabel cached tiles.
    std::make_shared<QGCTerrainElevationProvider>()};
// clang-format on

QString UrlFactory::getImageFormat(int qtMapId, QByteArrayView image)
{
    const SharedMapProvider provider = getMapProviderFromQtMapId(qtMapId);
    if (provider) {
        return provider->getImageFormat(image);
    }

    return QString("");
}

QString UrlFactory::getImageFormat(QStringView type, QByteArrayView image)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(type);
    if (provider) {
        return provider->getImageFormat(image);
    }

    return QString("");
}

QUrl UrlFactory::getTileURL(int qtMapId, int x, int y, int zoom)
{
    const SharedMapProvider provider = getMapProviderFromQtMapId(qtMapId);
    if (provider) {
        return provider->getTileURL(x, y, zoom);
    }

    return QUrl();
}

QUrl UrlFactory::getTileURL(QStringView type, int x, int y, int zoom)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(type);
    if (provider) {
        return provider->getTileURL(x, y, zoom);
    }

    return QUrl();
}

quint32 UrlFactory::averageSizeForType(QStringView type)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(type);
    if (provider) {
        return provider->getAverageSize();
    }

    return QGC_AVERAGE_TILE_SIZE;
}

bool UrlFactory::isElevation(int qtMapId)
{
    const SharedMapProvider provider = getMapProviderFromQtMapId(qtMapId);
    if (provider) {
        return provider->isElevationProvider();
    }

    return false;
}

int UrlFactory::long2tileX(QStringView mapType, double lon, int z)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(mapType);
    if (provider) {
        return provider->long2tileX(lon, z);
    }

    return 0;
}

int UrlFactory::lat2tileY(QStringView mapType, double lat, int z)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(mapType);
    if (provider) {
        return provider->lat2tileY(lat, z);
    }

    return 0;
}

QGCTileSet UrlFactory::getTileCount(int zoom, double topleftLon, double topleftLat, double bottomRightLon, double bottomRightLat, QStringView mapType)
{
    const SharedMapProvider provider = getMapProviderFromProviderType(mapType);
    if (provider) {
        // TODO: zoom = qBound(QGeoCameraCapabilities.minimumZoomLevel(), zoom, QGeoCameraCapabilities.maximumZoomLevel());
        zoom = qBound(1, zoom, QGC_MAX_MAP_ZOOM);
        return provider->getTileCount(zoom, topleftLon, topleftLat, bottomRightLon, bottomRightLat);
    }

    return QGCTileSet();
}

QString UrlFactory::getProviderTypeFromQtMapId(int qtMapId)
{
    if (qtMapId == -1) {
        return QString();
    }

    for (const SharedMapProvider &provider : _providers) {
        if (provider->getMapId() == qtMapId) {
            return provider->getMapName();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "map id not found:" << qtMapId;
    return QString();
}

SharedMapProvider UrlFactory::getMapProviderFromQtMapId(int qtMapId)
{
    if (qtMapId == -1) {
        return nullptr;
    }

    for (const SharedMapProvider &provider : _providers) {
        if (provider->getMapId() == qtMapId) {
            return provider;
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found from id:" << qtMapId;
    return nullptr;
}

SharedMapProvider UrlFactory::getMapProviderFromProviderType(QStringView type)
{
    if (type.isEmpty()) {
        return nullptr;
    }

    for (const SharedMapProvider &provider : _providers) {
        if (provider->getMapName() == type) {
            return provider;
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "type not found:" << type;
    return nullptr;
}

int UrlFactory::getQtMapIdFromProviderType(QStringView type)
{
    if (type.isEmpty()) {
        return -1;
    }

    for (const SharedMapProvider &provider : _providers) {
        if (provider->getMapName() == type) {
            return provider->getMapId();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "type not found:" << type;
    return -1;
}

QStringList UrlFactory::getElevationProviderTypes()
{
    QStringList types;
    for (const SharedMapProvider &provider : _providers) {
        if (provider->isElevationProvider()) {
            types.append(provider->getMapName());
        }
    }

    return types;
}

QStringList UrlFactory::getProviderTypes()
{
    QStringList types;
    for (const SharedMapProvider &provider : _providers) {
        types.append(provider->getMapName());
    }

    return types;
}

QString UrlFactory::providerTypeFromHash(int hash)
{
    for (const SharedMapProvider &provider : _providers) {
        const QString mapName = provider->getMapName();
        if (hashFromProviderType(mapName) == hash) {
            return mapName;
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found from hash:" << hash;
    return QString("");
}

int UrlFactory::hashFromProviderType(QStringView type)
{
    for (const SharedMapProvider &provider : _providers) {
        if (provider->getMapName() == type) {
            return provider->getMapId();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found for type:" << type;
    return -1;
}

QString UrlFactory::tileHashToType(QStringView tileHash)
{
    const int providerHash = tileHash.mid(0,10).toInt();
    return providerTypeFromHash(providerHash);
}

QString UrlFactory::getTileHash(QStringView type, int x, int y, int z)
{
    const int hash = hashFromProviderType(type);
    return QString::asprintf("%010d%08d%08d%03d", hash, x, y, z);
}
