#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtPositioning/QGeoCoordinate>

#include "TerrainRequest.h"
#include "TerrainTile.h"

class QNetworkAccessManager;
class TerrainDataMonitor;
class TerrainTileLoader;

/// Decoded tiles, for work on many heights off the main thread. A tile shares its heights, so a copy
/// costs nothing.
struct TerrainTiles
{
    TerrainStatus status = TerrainStatus::Unavailable;
    QHash<TerrainTile::Key, TerrainTile> tiles;  ///< those asked for that could be had: all of them if ok()

    bool ok() const { return status == TerrainStatus::Ok; }
};

/// Terrain heights from the QGC terrain tiles (QGCTerrainElevationProvider), read at their highest
/// zoom as the generator defines them: see TerrainSample.
///
/// A tile is read through TerrainTileLoader: from the tile cache, and from the network only if it
/// is not cached and the data version of the tiles is checked. Tiles of an offline elevation tile
/// set are therefore enough to answer without a connection. The decoded tiles most recently used
/// are kept in memory, at most kMaxTilesKept of them besides those a pending request needs, which
/// are never dropped.
///
/// Main thread only.
class TerrainElevation : public QObject
{
    Q_OBJECT

public:
    /// @param networkManager in place of one of its own, and @param dataMonitor in place of
    ///        TerrainDataMonitor::instance(): for unit tests
    explicit TerrainElevation(QObject* parent = nullptr, QNetworkAccessManager* networkManager = nullptr, TerrainDataMonitor* dataMonitor = nullptr);
    ~TerrainElevation() override;

    static TerrainElevation* instance();

    /// How long a tile that failed to load is left before it is tried again. For unit tests.
    void setFailedTileBackoffMs(qint64 backoffMs) { _failedTileBackoffMs = backoffMs; }

    /// How many decoded tiles are kept in memory. For unit tests.
    void setMaxTilesKept(qsizetype count) { _maxTilesKept = count; }

    /// Distance between the heights of a path: a pixel of the tiles at the equator, where it is largest
    static constexpr double kPathSpacingMeters = 19.1;

    /// The heights at once, for a caller that polls: nothing while a tile they need is loading,
    /// which this starts.
    std::optional<TerrainHeights> heightsIfLoaded(const QList<QGeoCoordinate>& coordinates);

    /// The heights at @a coordinates, in their order. No coordinates are answered ok, with no heights.
    /// @param context whose destruction drops the request. With none the request is never answered.
    /// @param done called once, later, on the main thread: never from within this call, and not at
    ///        all once the returned request is cancelled or @a context is destroyed
    [[nodiscard]] TerrainRequest requestHeights(const QList<QGeoCoordinate>& coordinates, const QObject* context, std::function<void(const TerrainHeights& result)> done);

    /// The heights along the straight segments between the coordinates of @a path: one at each
    /// coordinate, and between them one every kPathSpacingMeters at most, or further apart on a
    /// segment so long that it would have more than Geodesy::kInterpolatePathMaxPoints.
    /// @param context and @param done as for requestHeights
    [[nodiscard]] TerrainRequest requestPathHeights(const QList<QGeoCoordinate>& path, const QObject* context, std::function<void(const TerrainPathHeights& result)> done);

    /// Return the available tiles for @a keys once every request has loaded or stalled. An empty request succeeds.
    /// @param context and @param done as for requestHeights
    [[nodiscard]] TerrainRequest requestTiles(const QSet<TerrainTile::Key>& keys, const QObject* context, std::function<void(const TerrainTiles& result)> done);

signals:
    /// A tile missing from an earlier requestTiles result has loaded. Callers can request it again.
    void missingTileLoaded();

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

    struct DecodedTile
    {
        TerrainTile tile;
        qint64 lastUsed = 0;  ///< of the monotonic _useCounter, not a time
    };

    /// @param sampleSet nothing if a coordinate is outside the coverage of the tiles
    TerrainRequest _addRequest(std::optional<SampleSet> sampleSet, TerrainStatus status, const QObject* context,
                               std::function<void(TerrainStatus status, const QList<double>& heights)> done);
    /// @return nothing if a coordinate is outside the coverage of the tiles
    static std::optional<SampleSet> _sampleSet(const QList<QGeoCoordinate>& coordinates);
    void _scheduleAnswers();
    void _answerRequests();
    /// Whether the tiles can answer, starting the load of those that are neither loaded nor failed
    Readiness _readiness(const SampleSet& sampleSet);
    QList<double> _heights(const QList<TerrainSample>& samples) const;

    /// Marks the decoded tile as just used, so that it is among the last to be dropped
    /// @return false if the tile is not decoded
    bool _touchTile(const TerrainTile::Key& key);
    /// Drops the least recently used of the decoded tiles no pending request needs, down to
    /// _maxTilesKept of them
    void _evictStaleTiles();
    void _tileLoaded(const TerrainTile::Key& key, const TerrainTile& tile);
    void _tileFailed(const TerrainTile::Key& key, const QString& reason);
    bool _failedRecently(const TerrainTile::Key& key) const;
    bool _shouldWarnFailure();

    TerrainDataMonitor* _dataMonitor = nullptr;
    TerrainTileLoader* _loader = nullptr;

    QList<Request> _requests;
    bool _answersScheduled = false;

    QHash<TerrainTile::Key, DecodedTile> _tiles;
    qint64 _useCounter = 0;
    QHash<TerrainTile::Key, qint64> _failed;  ///< when the last load failed, ms since epoch; kept until it loads
    QSet<TerrainTile::Key> _leftOut;          ///< tiles missing from a requestTiles result, until they load
    QElapsedTimer _failureWarnTimer;          ///< restarted with each warning of a tile that did not load

    static constexpr qint64 kFailedTileBackoffMs = 5000;
    static constexpr int kFailureWarnIntervalMs = 10000;  ///< with no connection every tile fails
    /// About 64 MB decoded, at 256 KB a tile. Kept besides the tiles pending requests need, which
    /// they hold for as long as they are pending.
    static constexpr qsizetype kMaxTilesKept = 256;

    qint64 _failedTileBackoffMs = kFailedTileBackoffMs;
    qsizetype _maxTilesKept = kMaxTilesKept;
};
