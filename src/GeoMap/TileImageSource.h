/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <memory>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QQueue>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtGui/QImage>

#include "TileMath.h"

class MapProvider;
class QNetworkAccessManager;
class QNetworkReply;

/// Async cache-first source of map tile images for draping onto surface patches.
///
/// Thin adapter over QGC's existing map tile infrastructure: tile requests hit
/// the shared tile cache database first, fall back to a provider network fetch
/// on miss (URL/headers from the provider registry), and store fetched tiles
/// back into the cache. Patches are slippy-tile addressed, so one request maps
/// to exactly one provider tile. Where the provider has no imagery as fine as
/// the tile, the tile's image is its part of the nearest coarser tile that has.
///
/// Results are always delivered asynchronously. No signal is emitted for a
/// cancelled request. A few tiles are downloaded at once, and the others wait their turn. While the provider's server wants no requests, fetches wait
/// (TileServerPauses). Otherwise no internal retries: a failed request stays failed,
/// and consumers re-request on their own cadence.
class TileImageSource : public QObject
{
    Q_OBJECT

public:
    /// mapType is a provider type string from UrlFactory::getProviderTypes()
    /// (e.g. "Google Satellite"). With an unknown type every request fails
    /// (asynchronously) without touching the cache or network.
    /// \a networkManager overrides the internally created one (test injection
    /// seam); an injected manager is not owned and must outlive this object
    explicit TileImageSource(const QString& mapType, QObject* parent = nullptr, QNetworkAccessManager* networkManager = nullptr);

    /// Downloads beyond these wait their turn, first come first served.
    /// Well below 100: Qt closes an HTTP/2 connection, failing all its downloads, when an answer arrives to one it
    /// gave up more than 100 others ago. Downloads that time out together must not be that many.
    static constexpr int kMaxConcurrentDownloads = 32;

    /// How many levels coarser than the tile asked for the imagery shown in its place may be, for maps with a server
    static constexpr int kMaxCoarserTileLevels = 5;

    /// How many tiles are remembered as having no imagery, so that they are not asked for again. Beyond it they
    /// are all forgotten, which only costs asking for them once more.
    static constexpr int kMaxTilesWithoutImagery = 10000;

    /// The part of a tile's image that key, a tile within it, covers
    static QImage imageWithin(const QImage& image, const TileMath::TileKey& imageKey, const TileMath::TileKey& key);

    QString mapType() const { return _mapType; }

    /// Request the image for a tile. Returns a request id (> 0).
    int requestTileImage(const TileMath::TileKey& key);

    /// Cancel a pending request. A download under way still ends, and its tile is cached: a map that is panned
    /// would give up so many that Qt closes the connection (see kMaxConcurrentDownloads).
    void cancelRequest(int requestId);

    int pendingCount() const { return _pending.count(); }

#ifdef QGC_UNITTEST_BUILD
    /// Test hook: kMaxTilesWithoutImagery takes too many tiles to reach in a test
    void setMaxTilesWithoutImagery(int count) { _maxTilesWithoutImagery = count; }
#endif

signals:
    void tileImageReady(int requestId, const QImage& image);
    /// \a forGood: asking again would fail again, as for a tile without imagery or a missing access token
    void tileImageFailed(int requestId, bool forGood);

private:
    /// A request waiting for the image of a tile: the tile it asked for, or a coarser one that tile is within
    struct Waiter
    {
        int requestId = 0;
        TileMath::TileKey requestedKey;
    };

    /// Has the request wait for the image of key, which is requestedKey or a coarser tile it is within
    void _lookUp(int requestId, const TileMath::TileKey& requestedKey, const TileMath::TileKey& key);
    /// Has it wait for the tile that key is within instead; false when that would be too coarse for requestedKey
    bool _lookUpCoarserTile(int requestId, const TileMath::TileKey& requestedKey, const TileMath::TileKey& key);
    /// A request still waits for the lookup of key; a lookup whose requests were all cancelled is dropped
    bool _stillWanted(const TileMath::TileKey& key);
    /// Ends the lookup of key
    QList<Waiter> _takeWaiters(const TileMath::TileKey& key);
    void _fetchFromNetwork(const TileMath::TileKey& key);
    /// Downloads the tile, once fewer than kMaxConcurrentDownloads are under way
    void _startNetworkFetch(const TileMath::TileKey& key);
    void _downloadFinished(const TileMath::TileKey& key, QNetworkReply* reply);
    /// The provider has no imagery for key: each request waiting for it gets its part of a coarser tile, or fails
    void _showCoarserTile(const TileMath::TileKey& key, const QList<Waiter>& waiters, bool remember = true);
    void _failAsync(int requestId, bool forGood);
    void _deliver(const TileMath::TileKey& key, const QByteArray& data);
    void _finishSucceeded(const QList<Waiter>& waiters, const TileMath::TileKey& key, const QImage& image);
    void _finishFailed(int requestId, bool forGood);
    void _warnFailure(const TileMath::TileKey& key, const QString& reason);

    static constexpr int kFailureWarnIntervalMs = 10000;  ///< throttle for fetch-failure warnings

    const QString _mapType;
    const int _mapId;
    const std::shared_ptr<const MapProvider> _provider;  ///< null for an unknown map type, whose requests all fail
    QNetworkAccessManager* _networkManager = nullptr;
    int _requestIdCounter = 0;
    QSet<int> _pending;  ///< ids that have not finished or been cancelled
    /// The lookups in flight, each of one tile's image in the cache and then on the network, with every request that
    /// waits for it: tiles without imagery of their own all wait for the coarser tile they are within
    QHash<TileMath::TileKey, QList<Waiter>> _lookups;
    QQueue<TileMath::TileKey> _downloadQueue;      ///< lookups that wait for a download to end
    int _downloadCount = 0;
    QHash<int, TileMath::TileKey> _requestLookup;  ///< the lookup each pending request waits for
    QElapsedTimer _failureWarnTimer;               ///< restarted on each emitted failure warning
    QSet<TileMath::TileKey> _tilesWithoutImagery;  ///< the provider answered that it has none this fine
    /// Tiles that the server did not have when an offline set was downloaded, and whether it has said so again since
    QHash<TileMath::TileKey, bool> _offlineGaps;
    int _maxTilesWithoutImagery = kMaxTilesWithoutImagery;
};
