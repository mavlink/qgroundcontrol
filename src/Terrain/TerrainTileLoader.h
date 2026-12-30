#pragma once

#include <limits>

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QQueue>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtGui/QImage>

class QNetworkAccessManager;
class QNetworkReply;
class TerrainDataMonitor;

/// Loads QGC terrain tiles (QGCTerrainElevationProvider): from the tile cache first, and from the
/// network only when the tile is not cached and the data version of the tiles is checked
/// (TerrainDataMonitor), as many at once as its reader allows.
///
/// A cached body that does not decode as a tile is a miss, and the fetched tile replaces it in
/// the cache; a fetched body that is no tile, such as the sign-in page of a captive portal, is
/// never cached. A load answers with the decoded tile, so that each tile is decoded once.
///
/// The one load sequence for every reader of the tiles: TerrainElevation and GeoMap's
/// TerrariumTileFetcher each load through an instance of their own. Main thread only.
class TerrainTileLoader : public QObject
{
    Q_OBJECT

public:
    /// A slippy tile of the QGC terrain tiles
    struct TileKey
    {
        int x = 0;
        int y = 0;
        int zoom = 0;

        bool operator==(const TileKey& other) const = default;
    };

    static constexpr int kMaxConcurrentDownloads = 6;
    /// For a reader that cannot have its loads wait in turn behind a few downloads: a map, whose
    /// tiles in view would wait behind those it has since left
    static constexpr int kNoDownloadLimit = std::numeric_limits<int>::max();

    /// @param networkManager in place of one of its own, and @param dataMonitor in place of
    ///        TerrainDataMonitor::instance(): for unit tests
    /// @param maxConcurrentDownloads downloads beyond these wait their turn, first come first served
    explicit TerrainTileLoader(QObject* parent = nullptr, QNetworkAccessManager* networkManager = nullptr, TerrainDataMonitor* dataMonitor = nullptr,
                               int maxConcurrentDownloads = kMaxConcurrentDownloads);
    ~TerrainTileLoader() override;

    /// Starts loading the tile unless a load of it is under way. Answered by tileLoaded or
    /// tileFailed, always later, unless it is cancelled first.
    void load(const TileKey& key);

    /// Gives up the load of @a key, which is then not answered: a download that has not started
    /// is taken off the queue, and one under way is aborted. For a reader whose interest moves
    /// on, as a map's does when it is panned: tiles nobody waits for would hold up those wanted now.
    void cancel(const TileKey& key);

    /// True while a load of @a key waits for a check of the data version after one has failed:
    /// there is no connection, so the wait can be long and for nothing. The load answers
    /// tileFailed when the next check fails too, and goes on to the network when one succeeds.
    bool blockedOnFailedVersionCheck(const TileKey& key) const;

signals:
    /// @a image is the decoded tile (QGCTerrainElevationProvider::decodeTileImage), never null
    void tileLoaded(const TileKey& key, const QImage& image);
    void tileFailed(const TileKey& key, const QString& reason);
    /// The load of @a key cannot go to the network: the last check of the data version failed
    /// (see blockedOnFailedVersionCheck)
    void tileBlockedOnVersionCheck(const TileKey& key);

private:
    void _fetchFromNetwork(const TileKey& key);
    void _startDownloads();
    void _downloadFinished(const TileKey& key, QNetworkReply* reply);
    void _finishLoad(const TileKey& key, const QImage& image);
    void _failLoad(const TileKey& key, const QString& reason);

    /// Created on first use, since its constructors run from application statics that may be
    /// touched with no QCoreApplication (see _startDownloads)
    QNetworkAccessManager* _networkManager = nullptr;
    TerrainDataMonitor* _dataMonitor = nullptr;
    const QString _providerType;
    const int _mapId;
    const int _maxConcurrentDownloads;

    QSet<TileKey> _loading;               ///< every key between load() and its answer
    QSet<TileKey> _cancelled;             ///< cancelled while the cache or the version check had yet to answer
    QSet<TileKey> _awaitingVersionCheck;  ///< not cached, and the data version is not checked
    bool _versionCheckFailed = false;     ///< the last check of the data version to be answered
    QQueue<TileKey> _downloadQueue;
    QHash<TileKey, QNetworkReply*> _downloads;
};

size_t qHash(const TerrainTileLoader::TileKey& key, size_t seed = 0) noexcept;
