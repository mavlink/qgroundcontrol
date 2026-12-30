#pragma once

#include <array>
#include <memory>

#include <QtCore/QByteArrayView>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkRequest>

#include "QGCTileSet.h"

class MapProvider;
class ElevationProvider;

class UrlFactory
{
public:
    static QString getImageFormat(QStringView type, QByteArrayView image);
    static QString getImageFormat(int mapId, QByteArrayView image);

    static QUrl getTileURL(QStringView type, int x, int y, int zoom);
    static QUrl getTileURL(int mapId, int x, int y, int zoom);

    /// The request which downloads a tile from its provider. Its URL is empty for an unknown map id.
    static QNetworkRequest getNetworkRequest(int mapId, int x, int y, int zoom);

    static quint32 averageSizeForType(QStringView type);

    static bool isElevation(int mapId);

    static int long2tileX(QStringView mapType, double lon, int z);
    static int lat2tileY(QStringView mapType, double lat, int z);

    static QGCTileSet getTileCount(int zoom, double topleftLon, double topleftLat, double bottomRightLon, double bottomRightLat, QStringView mapType);

    static const QList<std::shared_ptr<const MapProvider>>& getProviders() { return _providers; }

    /// Cache ids of providers that were removed, or whose tiles were of the wrong map. The tile cache deletes their tiles.
    /// 9: TianDiTu Road, when it was the labels for satellite images
    /// 27, 28: MapQuest Map and MapQuest Sat, whose servers are gone
    /// 40: Auterion Copernicus elevation
    /// 41: Tilezen terrarium elevation
    static constexpr std::array<int, 5> kRetiredCacheIds = {9, 27, 28, 40, 41};

    static QStringList getElevationProviderTypes();
    static QStringList getProviderTypes();
    static int getMapIdFromProviderType(QStringView type);
    static QString getProviderTypeFromMapId(int mapId);
    static std::shared_ptr<const MapProvider> getMapProviderFromMapId(int mapId);
    static std::shared_ptr<const MapProvider> getMapProviderFromProviderType(QStringView type);
    static QString providerTypeFromCacheId(int cacheId);

    /// The provider's permanent cache id (MapProvider::cacheId). The tile cache stores it as the
    /// provider of each tile, and it is the first ten digits of every tile hash.
    static int cacheIdFromProviderType(QStringView type);
    static QString tileHashToType(QStringView tileHash);
    /// The hash of a tile of the source that the settings name now, so for the main thread only. Empty for an unknown
    /// provider type.
    static QString getTileHash(QStringView type, int x, int y, int z);
    static QString getTileHash(QStringView type, int x, int y, int z, const QString& sourceSuffix);
    /// The hash of the same tile of the source that the settings name now. Main thread only.
    static QString tileHashOfCurrentSource(const QString& tileHash);

    /// Ends the hashes of the tiles of the source that the settings name now: '-' and a digest of the settings. Empty
    /// for a provider with a fixed source, or whose source is not set. Main thread only.
    static QString sourceSuffix(QStringView type);
    /// The suffixes that are not empty, by cache id. Main thread only.
    static QHash<int, QString> sourceSuffixes();

    /// Digits of the fields of a tile hash, which follow each other as cache id, x, y, zoom, before the source suffix.
    /// Every tile cache stores the hashes of its tiles, so the layout is permanent.
    static constexpr int kHashCacheIdDigits = 10;
    static constexpr int kHashXYDigits = 8;
    static constexpr int kHashZoomDigits = 3;
    static constexpr int kHashLengthWithoutSource = kHashCacheIdDigits + (2 * kHashXYDigits) + kHashZoomDigits;

private:
    template <typename Provider>
    static std::shared_ptr<const MapProvider> _provider(int cacheId);

    static const QList<std::shared_ptr<const MapProvider>> _providers;
};

typedef std::shared_ptr<const MapProvider> SharedMapProvider;
typedef std::shared_ptr<const ElevationProvider> SharedElevationProvider;
