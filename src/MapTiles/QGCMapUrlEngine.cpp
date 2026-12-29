#include "QGCMapUrlEngine.h"

#include <chrono>

#include <QtCore/QCryptographicHash>
#include <QtCore/QUrl>
#include <QtCore/QtMinMax>

#include "BingMapProvider.h"
#include "ElevationMapProvider.h"
#include "EsriMapProvider.h"
#include "Fact.h"
#include "GenericMapProvider.h"
#include "GoogleMapProvider.h"
#include "MapboxMapProvider.h"
#include "QGCLoggingCategory.h"
#include "QGCTileSet.h"
#include "TianDiTuProvider.h"

QGC_LOGGING_CATEGORY(QGCMapUrlEngineLog, "MapTiles.QGCMapUrlEngine")

namespace {

// Keep pooled sockets warm across sparse tile/terrain fetches; Qt 6.11 otherwise reaps idle ones after 2 min.
constexpr int kConnectionCacheExpirySecs = 300;
constexpr std::chrono::seconds kTcpKeepAliveIdle{60};
constexpr std::chrono::seconds kTcpKeepAliveInterval{30};
constexpr int kTcpKeepAliveProbeCount = 3;

#if defined Q_OS_MACOS
constexpr const char* kTileUserAgent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 14.5; rv:125.0) Gecko/20100101 Firefox/125.0";
#elif defined Q_OS_WIN
constexpr const char* kTileUserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:100.0) Gecko/20100101 Firefox/112.0";
#elif defined Q_OS_ANDROID
constexpr const char* kTileUserAgent = "Mozilla/5.0 (Android 13; Tablet; rv:68.0) Gecko/68.0 Firefox/112.0";
#elif defined Q_OS_LINUX
constexpr const char* kTileUserAgent = "Mozilla/5.0 (X11; Linux x86_64; rv:109.0) Gecko/20100101 Firefox/112.0";
#else
constexpr const char* kTileUserAgent = "Qt Location based application";
#endif

}  // namespace

QNetworkRequest UrlFactory::getNetworkRequest(int mapId, int x, int y, int zoom)
{
    const SharedMapProvider mapProvider = getMapProviderFromMapId(mapId);
    if (!mapProvider) {
        return QNetworkRequest();
    }

    QNetworkRequest request;
    request.setUrl(mapProvider->getTileURL(x, y, zoom));
    request.setPriority(QNetworkRequest::NormalPriority);
    request.setTransferTimeout(10000);

    request.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("*/*"));
    const char* const providerUserAgent = mapProvider->userAgent();
    request.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(providerUserAgent ? providerUserAgent : kTileUserAgent));
    const QByteArray referrer = mapProvider->getReferrer().toUtf8();
    if (!referrer.isEmpty()) {
        request.setRawHeader(QByteArrayLiteral("Referer"), referrer);
    }
    const QByteArray token = mapProvider->getToken();
    if (!token.isEmpty()) {
        request.setRawHeader(QByteArrayLiteral("User-Token"), token);
    }
    request.setRawHeader(QByteArrayLiteral("Connection"), QByteArrayLiteral("keep-alive"));
    request.setAttribute(QNetworkRequest::ConnectionCacheExpiryTimeoutSecondsAttribute, kConnectionCacheExpirySecs);
    request.setTcpKeepAliveIdleTimeBeforeProbes(kTcpKeepAliveIdle);
    request.setTcpKeepAliveIntervalBetweenProbes(kTcpKeepAliveInterval);
    request.setTcpKeepAliveProbeCount(kTcpKeepAliveProbeCount);

    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    request.setAttribute(QNetworkRequest::BackgroundRequestAttribute, true);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, true);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute, false);

    return request;
}

template <typename Provider>
SharedMapProvider UrlFactory::_provider(int cacheId)
{
    auto provider = std::make_shared<Provider>();
    MapProvider& base = *provider;
    base._cacheId = cacheId;
    return provider;
}

// Cache ids are permanent: the tile cache stores them, so never change or reuse one. A new
// provider takes the next unused number, wherever it goes in the list. A removed provider's
// number goes into kRetiredCacheIds.
// clang-format off: one provider per line
const QList<SharedMapProvider> UrlFactory::_providers = {
#ifndef QGC_NO_GOOGLE_MAPS
    _provider<GoogleStreetMapProvider>(1),
    _provider<GoogleSatelliteMapProvider>(2),
    _provider<GoogleTerrainMapProvider>(3),
    _provider<GoogleHybridMapProvider>(4),
    _provider<GoogleLabelsMapProvider>(5),
#endif
    _provider<BingRoadMapProvider>(6),
    _provider<BingSatelliteMapProvider>(7),
    _provider<BingHybridMapProvider>(8),

    _provider<TianDiTuRoadProvider>(44),
    _provider<TianDiTuSatelliteProvider>(10),
    _provider<StatkartTopoMapProvider>(11),
    _provider<StatkartBaseMapProvider>(12),
    _provider<SvalbardMapProvider>(13),

    _provider<EniroMapProvider>(14),

    _provider<EsriWorldStreetMapProvider>(15),
    _provider<EsriWorldSatelliteMapProvider>(16),
    _provider<EsriTerrainMapProvider>(17),

    _provider<MapboxStreetMapProvider>(18),
    _provider<MapboxLightMapProvider>(19),
    _provider<MapboxDarkMapProvider>(20),
    _provider<MapboxSatelliteMapProvider>(21),
    _provider<MapboxHybridMapProvider>(22),
    _provider<MapboxStreetsBasicMapProvider>(23),
    _provider<MapboxOutdoorsMapProvider>(24),
    _provider<MapboxBrightMapProvider>(25),
    _provider<MapboxCustomMapProvider>(26),

    _provider<MapQuestMapMapProvider>(27),
    _provider<MapQuestSatMapProvider>(28),

    _provider<VWorldStreetMapProvider>(29),
    _provider<VWorldSatMapProvider>(30),

    _provider<JapanStdMapProvider>(31),
    _provider<JapanSeamlessMapProvider>(32),
    _provider<JapanAnaglyphMapProvider>(33),
    _provider<JapanSlopeMapProvider>(34),
    _provider<JapanReliefMapProvider>(35),

    _provider<LINZBasemapMapProvider>(36),

    _provider<OpenStreetMapProvider>(37),

    _provider<OpenAIPMapProvider>(38),

    _provider<CustomURLMapProvider>(39),

    _provider<QGCTerrainElevationProvider>(42),

    _provider<ImportedMapProvider>(43)};
// clang-format on

QString UrlFactory::getImageFormat(int mapId, QByteArrayView image)
{
    const SharedMapProvider provider = getMapProviderFromMapId(mapId);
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

QUrl UrlFactory::getTileURL(int mapId, int x, int y, int zoom)
{
    const SharedMapProvider provider = getMapProviderFromMapId(mapId);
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

bool UrlFactory::isElevation(int mapId)
{
    const SharedMapProvider provider = getMapProviderFromMapId(mapId);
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
        zoom = qBound(0, zoom, QGC_MAX_MAP_ZOOM);
        return provider->getTileCount(zoom, topleftLon, topleftLat, bottomRightLon, bottomRightLat);
    }

    return QGCTileSet();
}

QString UrlFactory::getProviderTypeFromMapId(int mapId)
{
    if (mapId == -1) {
        return QString();
    }

    for (const SharedMapProvider& provider : _providers) {
        if (provider->getMapId() == mapId) {
            return provider->getMapName();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "map id not found:" << mapId;
    return QString();
}

SharedMapProvider UrlFactory::getMapProviderFromMapId(int mapId)
{
    if (mapId == -1) {
        return nullptr;
    }

    for (const SharedMapProvider& provider : _providers) {
        if (provider->getMapId() == mapId) {
            return provider;
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found from id:" << mapId;
    return nullptr;
}

SharedMapProvider UrlFactory::getMapProviderFromProviderType(QStringView type)
{
    if (type.isEmpty()) {
        return nullptr;
    }

    for (const SharedMapProvider& provider : _providers) {
        if (provider->getMapName() == type) {
            return provider;
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "type not found:" << type;
    return nullptr;
}

int UrlFactory::getMapIdFromProviderType(QStringView type)
{
    if (type.isEmpty()) {
        return -1;
    }

    for (const SharedMapProvider& provider : _providers) {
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
    for (const SharedMapProvider& provider : _providers) {
        if (provider->isElevationProvider()) {
            types.append(provider->getMapName());
        }
    }

    return types;
}

QStringList UrlFactory::getProviderTypes()
{
    QStringList types;
    for (const SharedMapProvider& provider : _providers) {
        types.append(provider->getMapName());
    }

    return types;
}

QString UrlFactory::providerTypeFromCacheId(int cacheId)
{
    if (cacheId == -1) {
        return QString();
    }

    for (const SharedMapProvider& provider : _providers) {
        if (provider->cacheId() == cacheId) {
            return provider->getMapName();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found from cache id:" << cacheId;
    return QString("");
}

int UrlFactory::cacheIdFromProviderType(QStringView type)
{
    if (type.isEmpty()) {
        return -1;
    }

    for (const SharedMapProvider& provider : _providers) {
        if (provider->getMapName() == type) {
            return provider->cacheId();
        }
    }

    qCWarning(QGCMapUrlEngineLog) << "provider not found for type:" << type;
    return -1;
}

QString UrlFactory::tileHashToType(QStringView tileHash)
{
    const int cacheId = tileHash.mid(0, kHashCacheIdDigits).toInt();
    return providerTypeFromCacheId(cacheId);
}

QString UrlFactory::getTileHash(QStringView type, int x, int y, int z)
{
    return getTileHash(type, x, y, z, sourceSuffix(type));
}

QString UrlFactory::getTileHash(QStringView type, int x, int y, int z, const QString& sourceSuffix)
{
    const int cacheId = cacheIdFromProviderType(type);
    if (cacheId < 0) {
        return QString();
    }
    return QString::asprintf("%0*d%0*d%0*d%0*d", kHashCacheIdDigits, cacheId, kHashXYDigits, x, kHashXYDigits, y, kHashZoomDigits, z) + sourceSuffix;
}

QString UrlFactory::tileHashOfCurrentSource(const QString& tileHash)
{
    return tileHash.left(kHashLengthWithoutSource) + sourceSuffix(tileHashToType(tileHash));
}

QString UrlFactory::sourceSuffix(QStringView type)
{
    for (const SharedMapProvider& provider : _providers) {
        if (provider->getMapName() != type) {
            continue;
        }
        QStringList values;
        const QList<Fact*> settings = provider->sourceSettings();
        for (const Fact* const setting : settings) {
            values.append(setting->rawValue().toString());
        }
        if (values.join(QString()).isEmpty()) {
            return QString();
        }
        // Not qHash(), whose values differ between runs: the cache stores the hashes
        const QByteArray digest = QCryptographicHash::hash(values.join(u'\n').toUtf8(), QCryptographicHash::Sha256).toHex();
        return u'-' + QString::fromLatin1(digest.first(8));
    }
    return QString();
}

QHash<int, QString> UrlFactory::sourceSuffixes()
{
    QHash<int, QString> suffixes;
    for (const SharedMapProvider& provider : _providers) {
        const QString suffix = sourceSuffix(provider->getMapName());
        if (!suffix.isEmpty()) {
            suffixes.insert(provider->cacheId(), suffix);
        }
    }
    return suffixes;
}
