#include "TerrainElevation.h"

#include <algorithm>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDateTime>
#include <QtCore/QtMath>

#include "Geodesy.h"
#include "QGCLoggingCategory.h"
#include "TerrainDataMonitor.h"
#include "TerrainTileLoader.h"

QGC_LOGGING_CATEGORY(TerrainElevationLog, "Terrain.TerrainElevation")

Q_APPLICATION_STATIC(TerrainElevation, _terrainElevation);

/// The loader's key of a tile of the zoom heights are read from
static TerrainTileLoader::TileKey terrainLoaderKey(const TerrainTile::Key& key)
{
    return TerrainTileLoader::TileKey{.x = key.x, .y = key.y, .zoom = TerrainTile::kZoom};
}

TerrainElevation* TerrainElevation::instance()
{
    return _terrainElevation();
}

TerrainElevation::TerrainElevation(QObject* parent, QNetworkAccessManager* networkManager, TerrainDataMonitor* dataMonitor)
    : QObject(parent)
    , _dataMonitor(dataMonitor ? dataMonitor : TerrainDataMonitor::instance())
    , _loader(new TerrainTileLoader(this, networkManager, _dataMonitor))
{
    // Heights decoded from tiles the cache has just deleted would outlive the correction. What
    // failed to load before it is forgotten too: the next request tries every tile afresh.
    (void) connect(_dataMonitor, &TerrainDataMonitor::dataVersionChanged, this, [this]() {
        _tiles.clear();
        _failed.clear();
    });

    (void) connect(_loader, &TerrainTileLoader::tileLoaded, this, [this](const TerrainTileLoader::TileKey& key, const QImage& image) {
        const std::optional<TerrainTile> tile = TerrainTile::fromImage(image);
        if (tile) {
            _tileLoaded({key.x, key.y}, *tile);
        } else {
            // The loader answers with decoded tiles: not expected
            _tileFailed({key.x, key.y}, QStringLiteral("the tile could not be decoded"));
        }
    });
    (void) connect(_loader, &TerrainTileLoader::tileFailed, this, [this](const TerrainTileLoader::TileKey& key, const QString& reason) { _tileFailed({key.x, key.y}, reason); });
    (void) connect(_loader, &TerrainTileLoader::tileBlockedOnVersionCheck, this, [this]() {
        // No request waits for such a tile any longer
        _scheduleAnswers();
    });
}

TerrainElevation::~TerrainElevation() = default;

std::optional<TerrainElevation::SampleSet> TerrainElevation::_sampleSet(const QList<QGeoCoordinate>& coordinates)
{
    SampleSet sampleSet;
    for (const QGeoCoordinate& coordinate : coordinates) {
        const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
        if (!sample) {
            return std::nullopt;
        }
        sampleSet.samples.append(*sample);
        sampleSet.tiles.insert(sample->tile());
        for (const TerrainTile::Key& key : sample->neighborTiles()) {
            sampleSet.neighborTiles.insert(key);
        }
    }
    sampleSet.neighborTiles.subtract(sampleSet.tiles);
    return sampleSet;
}

std::optional<TerrainHeights> TerrainElevation::heightsIfLoaded(const QList<QGeoCoordinate>& coordinates)
{
    const std::optional<SampleSet> sampleSet = _sampleSet(coordinates);
    if (!sampleSet) {
        return TerrainHeights{.status = TerrainStatus::OutsideCoverage, .heights = {}};
    }

    switch (_readiness(*sampleSet)) {
    case Readiness::Ready:
        return TerrainHeights{.status = TerrainStatus::Ok, .heights = _heights(sampleSet->samples)};
    case Readiness::Failed:
        return TerrainHeights{.status = TerrainStatus::Unavailable, .heights = {}};
    case Readiness::Loading:
        break;
    }
    return std::nullopt;
}

TerrainRequest TerrainElevation::requestHeights(const QList<QGeoCoordinate>& coordinates, const QObject* context, std::function<void(const TerrainHeights& result)> done)
{
    return _addRequest(_sampleSet(coordinates), TerrainStatus::Ok, context,
                       [done = std::move(done)](TerrainStatus status, const QList<double>& heights) { done(TerrainHeights{.status = status, .heights = heights}); });
}

TerrainRequest TerrainElevation::requestPathHeights(const QList<QGeoCoordinate>& path, const QObject* context, std::function<void(const TerrainPathHeights& result)> done)
{
    QList<QGeoCoordinate> coordinates;
    QList<TerrainPathHeights::Segment> segments;  // their heights are filled in by the answer
    QList<qsizetype> segmentPoints;
    for (qsizetype i = 0; i < path.count() - 1; i++) {
        const double distance = Geodesy::geodesicDistance(path[i], path[i + 1]);
        // A very long segment has the most points interpolatePath returns, further apart
        const int pointCount = qBound(2, qCeil(distance / kPathSpacingMeters) + 1, Geodesy::kInterpolatePathMaxPoints);
        const QList<QGeoCoordinate> points = Geodesy::interpolatePath(path[i], path[i + 1], pointCount);
        coordinates += points;
        const double spaces = static_cast<double>(qMax<qsizetype>(1, points.count() - 1));
        segments.append(TerrainPathHeights::Segment{.distanceBetween = distance / spaces, .heights = {}});
        segmentPoints.append(points.count());
    }

    TerrainStatus status = TerrainStatus::Ok;
    if (segments.isEmpty()) {
        qCWarning(TerrainElevationLog) << "a path needs at least two coordinates, got" << path.count();
        status = TerrainStatus::Unavailable;
    }

    return _addRequest(_sampleSet(coordinates), status, context, [done = std::move(done), segments, segmentPoints](TerrainStatus answer, const QList<double>& heights) mutable {
        TerrainPathHeights result{.status = answer, .segments = {}};
        if (result.ok()) {
            qsizetype first = 0;
            for (qsizetype i = 0; i < segments.count(); i++) {
                segments[i].heights = heights.mid(first, segmentPoints[i]);
                first += segmentPoints[i];
            }
            result.segments = segments;
        }
        done(result);
    });
}

TerrainRequest TerrainElevation::requestTiles(const QSet<TerrainTile::Key>& keys, const QObject* context, std::function<void(const TerrainTiles& result)> done)
{
    // Asked for as the neighboring tiles of a height are: one that cannot be had is done without
    SampleSet sampleSet;
    sampleSet.neighborTiles = keys;
    return _addRequest(std::move(sampleSet), TerrainStatus::Ok, context, [this, keys, done = std::move(done)](TerrainStatus /* status */, const QList<double>& /* heights */) {
        TerrainTiles result;
        for (const TerrainTile::Key& key : keys) {
            const auto it = _tiles.constFind(key);
            if (it != _tiles.constEnd()) {
                result.tiles.insert(key, it->tile);
            } else {
                _leftOut.insert(key);
            }
        }
        if (result.tiles.count() == keys.count()) {
            result.status = TerrainStatus::Ok;
        }
        done(result);
    });
}

TerrainRequest TerrainElevation::_addRequest(std::optional<SampleSet> sampleSet, TerrainStatus status, const QObject* context,
                                             std::function<void(TerrainStatus status, const QList<double>& heights)> done)
{
    Request request;
    request.status = status;
    request.context = context;
    request.finished = std::make_shared<bool>(false);
    request.done = std::move(done);

    if (sampleSet) {
        request.sampleSet = std::move(*sampleSet);
    } else if (request.status == TerrainStatus::Ok) {
        request.status = TerrainStatus::OutsideCoverage;
    }

    TerrainRequest handle(request.finished);
    _requests.append(std::move(request));
    _scheduleAnswers();
    return handle;
}

void TerrainElevation::_scheduleAnswers()
{
    if (_answersScheduled) {
        return;
    }
    _answersScheduled = true;
    (void) QMetaObject::invokeMethod(this, &TerrainElevation::_answerRequests, Qt::QueuedConnection);
}

void TerrainElevation::_answerRequests()
{
    _answersScheduled = false;

    // A callback may make a request, which must wait its turn
    QList<Request> requests = std::exchange(_requests, {});
    for (Request& request : requests) {
        if (*request.finished || request.context.isNull()) {
            continue;
        }

        TerrainStatus status = request.status;
        if (status == TerrainStatus::Ok) {
            const Readiness readiness = _readiness(request.sampleSet);
            if (readiness == Readiness::Loading) {
                _requests.append(std::move(request));
                continue;
            }
            if (readiness == Readiness::Failed) {
                status = TerrainStatus::Unavailable;
            }
        }
        *request.finished = true;
        request.done(status, (status == TerrainStatus::Ok) ? _heights(request.sampleSet.samples) : QList<double>());
    }

    // The requests just answered no longer hold their tiles
    _evictStaleTiles();
}

TerrainElevation::Readiness TerrainElevation::_readiness(const SampleSet& sampleSet)
{
    bool loading = false;
    for (const TerrainTile::Key& key : sampleSet.tiles) {
        if (_touchTile(key)) {
            continue;
        }
        if (_failedRecently(key)) {
            return Readiness::Failed;
        }
        _loader->load(terrainLoaderKey(key));
        if (_loader->blockedOnFailedVersionCheck(terrainLoaderKey(key))) {
            return Readiness::Failed;
        }
        loading = true;
    }
    for (const TerrainTile::Key& key : sampleSet.neighborTiles) {
        if (_touchTile(key)) {
            continue;
        }
        // One that has failed is done without (see TerrainSample) until it loads. It is tried
        // again, but nothing waits for that: downloads that time out one after another would
        // otherwise leave the first out of its backoff, and loading again, as the last one fails
        const bool failedBefore = _failed.contains(key);
        if (!_failedRecently(key)) {
            _loader->load(terrainLoaderKey(key));
        }
        if (!failedBefore && !_loader->blockedOnFailedVersionCheck(terrainLoaderKey(key))) {
            loading = true;
        }
    }
    return loading ? Readiness::Loading : Readiness::Ready;
}

bool TerrainElevation::_touchTile(const TerrainTile::Key& key)
{
    const auto it = _tiles.find(key);
    if (it == _tiles.end()) {
        return false;
    }
    it->lastUsed = ++_useCounter;
    return true;
}

QList<double> TerrainElevation::_heights(const QList<TerrainSample>& samples) const
{
    const auto tileAt = [this](const TerrainTile::Key& key) -> const TerrainTile* {
        const auto it = _tiles.constFind(key);
        return (it == _tiles.constEnd()) ? nullptr : &it->tile;
    };

    QList<double> heights;
    heights.reserve(samples.count());
    for (const TerrainSample& sample : samples) {
        heights.append(sample.height(tileAt));
    }
    return heights;
}

void TerrainElevation::_evictStaleTiles()
{
    if (_tiles.count() <= _maxTilesKept) {
        return;
    }

    // A request in progress must never lose a tile it is waiting to read
    QSet<TerrainTile::Key> needed;
    for (const Request& request : std::as_const(_requests)) {
        needed.unite(request.sampleSet.tiles);
        needed.unite(request.sampleSet.neighborTiles);
    }

    QList<std::pair<qint64, TerrainTile::Key>> droppable;
    for (auto it = _tiles.cbegin(); it != _tiles.cend(); ++it) {
        if (!needed.contains(it.key())) {
            droppable.append({it->lastUsed, it.key()});
        }
    }

    // The limit is on the tiles no pending request needs. Counting those it does need against
    // it, a request that needs more than the limit would have every other tile dropped as it
    // loads, and a caller that polls (heightsIfLoaded) would never find its tile.
    const qsizetype excess = droppable.count() - _maxTilesKept;
    if (excess <= 0) {
        return;
    }
    // Only which tiles are the least recently used matters, not their order
    std::nth_element(droppable.begin(), droppable.begin() + excess, droppable.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (qsizetype i = 0; i < excess; i++) {
        (void) _tiles.remove(droppable[i].second);
    }
}

void TerrainElevation::_tileLoaded(const TerrainTile::Key& key, const TerrainTile& tile)
{
    _failed.remove(key);
    _tiles.insert(key, DecodedTile{.tile = tile, .lastUsed = ++_useCounter});
    _evictStaleTiles();
    _scheduleAnswers();
    if (_leftOut.remove(key)) {
        emit missingTileLoaded();
    }
}

void TerrainElevation::_tileFailed(const TerrainTile::Key& key, const QString& reason)
{
    _failed.insert(key, QDateTime::currentMSecsSinceEpoch());
    if (_shouldWarnFailure()) {
        qCWarning(TerrainElevationLog) << "terrain tile" << key.x << key.y << "not loaded:" << reason;
    } else {
        qCDebug(TerrainElevationLog) << "terrain tile" << key.x << key.y << "not loaded:" << reason << "(warning suppressed)";
    }
    // Not answered from here: a load can fail while a request is being added or answered
    _scheduleAnswers();
}

bool TerrainElevation::_failedRecently(const TerrainTile::Key& key) const
{
    const auto it = _failed.constFind(key);
    return (it != _failed.constEnd()) && ((QDateTime::currentMSecsSinceEpoch() - it.value()) < _failedTileBackoffMs);
}

bool TerrainElevation::_shouldWarnFailure()
{
    if (_failureWarnTimer.isValid() && (_failureWarnTimer.elapsed() < kFailureWarnIntervalMs)) {
        return false;
    }
    _failureWarnTimer.restart();
    return true;
}
