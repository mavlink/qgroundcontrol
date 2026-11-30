#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QQueue>
#include <QtCore/QSet>
#include <QtPositioning/QGeoCoordinate>

#include "TerrainRequest.h"
#include "TerrainTile.h"

class QNetworkAccessManager;
class QNetworkReply;
class TerrainDataMonitor;

/// Terrain heights from the QGC terrain tiles (QGCTerrainElevationProvider), read at their highest
/// zoom as the generator defines them: see TerrainSample.
///
/// A tile is read from the tile cache, and from the network only if it is not cached and the data
/// version of the tiles is checked (TerrainDataMonitor): the cache would take the tile for one of
/// the version it has recorded. Tiles of an offline elevation tile set are therefore enough to
/// answer without a connection. Decoded tiles are kept for the session.
///
/// Main thread only.
class TerrainElevation : public QObject
{
    Q_OBJECT

public:
    /// @param networkManager in place of one of its own, and @param dataMonitor in place of
    ///        TerrainDataMonitor::instance(): for unit tests
    explicit TerrainElevation(QObject* parent = nullptr, QNetworkAccessManager* networkManager = nullptr,
                              TerrainDataMonitor* dataMonitor = nullptr);
    ~TerrainElevation() override;

    static TerrainElevation* instance();

    /// How long a tile that failed to load is left before it is tried again. For unit tests.
    void setFailedTileBackoffMs(qint64 backoffMs) { _failedTileBackoffMs = backoffMs; }

    /// Distance between the heights of a path: a pixel of the tiles at the equator, where it is largest
    static constexpr double kPathSpacingMeters = 19.1;

    /// The heights at once, for a caller that polls: nothing while a tile they need is loading,
    /// which this starts.
    std::optional<TerrainHeights> heightsIfLoaded(const QList<QGeoCoordinate>& coordinates);

    /// The heights at @a coordinates, in their order. No coordinates are answered ok, with no heights.
    /// @param context whose destruction drops the request. With none the request is never answered.
    /// @param done called once, later, on the main thread: never from within this call, and not at
    ///        all once the returned request is cancelled or @a context is destroyed
    [[nodiscard]] TerrainRequest requestHeights(const QList<QGeoCoordinate>& coordinates, const QObject* context,
                                                std::function<void(const TerrainHeights& result)> done);

    /// The heights along the straight segments between the coordinates of @a path: one at each
    /// coordinate, and between them one every kPathSpacingMeters at most, or further apart on a
    /// segment so long that it would have more than QGCGeo::kInterpolatePathMaxPoints.
    /// @param context and @param done as for requestHeights
    [[nodiscard]] TerrainRequest requestPathHeights(const QList<QGeoCoordinate>& path, const QObject* context,
                                                    std::function<void(const TerrainPathHeights& result)> done);

private:
    enum class Readiness
    {
        Ready,
        Loading,
        Failed,
    };

    /// What it takes to read the heights at some coordinates
    struct SampleSet
    {
        QList<TerrainSample> samples;
        QSet<TerrainTile::Key> tiles;          ///< every one of them is needed
        QSet<TerrainTile::Key> neighborTiles;  ///< used if they can be had
    };

    struct Request
    {
        TerrainStatus status = TerrainStatus::Ok;  ///< other than Ok: the answer, known from the start
        SampleSet sampleSet;
        QPointer<const QObject> context;
        std::shared_ptr<bool> finished;  ///< set by a cancelled TerrainRequest, and here as it is answered
        std::function<void(TerrainStatus status, const QList<double>& heights)> done;
    };

    TerrainRequest _addRequest(const QList<QGeoCoordinate>& coordinates, TerrainStatus status, const QObject* context,
                               std::function<void(TerrainStatus status, const QList<double>& heights)> done);
    /// @return nothing if a coordinate is outside the coverage of the tiles
    static std::optional<SampleSet> _sampleSet(const QList<QGeoCoordinate>& coordinates);
    void _scheduleAnswers();
    void _answerRequests();
    /// Whether the tiles can answer, starting the load of those that are neither loaded nor failed
    Readiness _readiness(const SampleSet& sampleSet);
    QList<double> _heights(const QList<TerrainSample>& samples) const;

    void _loadTile(const TerrainTile::Key& key);
    void _fetchFromNetwork(const TerrainTile::Key& key);
    /// The tile is not cached and the last check of the data version failed: there is no
    /// connection, so the wait for the next check can be long and for nothing. The tile counts
    /// as failed until that check is answered, and is fetched then if it succeeds.
    bool _awaitsCheckAfterOneFailed(const TerrainTile::Key& key) const;
    void _startDownloads();
    void _downloadFinished(const TerrainTile::Key& key, QNetworkReply* reply);
    void _tileLoaded(const TerrainTile::Key& key, const TerrainTile& tile);
    void _tileFailed(const TerrainTile::Key& key, const QString& reason);
    bool _failedRecently(const TerrainTile::Key& key) const;
    bool _shouldWarnFailure();

    QNetworkAccessManager* _networkManager = nullptr;
    TerrainDataMonitor* _dataMonitor = nullptr;
    const QString _providerType;
    const int _mapId;

    QList<Request> _requests;
    bool _answersScheduled = false;

    QHash<TerrainTile::Key, TerrainTile> _tiles;
    QSet<TerrainTile::Key> _loading;
    QHash<TerrainTile::Key, qint64> _failed;       ///< when the last load failed, ms since epoch; kept until it loads
    QSet<TerrainTile::Key> _awaitingVersionCheck;  ///< not cached, and the data version is not checked
    bool _versionCheckFailed = false;              ///< the last check of the data version to be answered
    QQueue<TerrainTile::Key> _downloadQueue;
    QHash<TerrainTile::Key, QNetworkReply*> _downloads;
    QElapsedTimer _failureWarnTimer;  ///< restarted with each warning of a tile that did not load

    static constexpr qint64 kFailedTileBackoffMs = 5000;
    static constexpr int kMaxConcurrentDownloads = 6;
    static constexpr int kFailureWarnIntervalMs = 10000;  ///< with no connection every tile fails

    qint64 _failedTileBackoffMs = kFailedTileBackoffMs;
};
