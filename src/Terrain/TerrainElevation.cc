#include "TerrainElevation.h"

#include <memory>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDateTime>
#include <QtCore/QtMath>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCGeo.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCNetworkHelper.h"
#include "QGeoFileTileCacheQGC.h"
#include "QGeoTileFetcherQGC.h"
#include "TerrainDataMonitor.h"

QGC_LOGGING_CATEGORY(TerrainElevationLog, "Terrain.TerrainElevation")

Q_APPLICATION_STATIC(TerrainElevation, _terrainElevation);

TerrainElevation* TerrainElevation::instance()
{
    return _terrainElevation();
}

TerrainElevation::TerrainElevation(QObject* parent, QNetworkAccessManager* networkManager,
                                   TerrainDataMonitor* dataMonitor)
    : QObject(parent)
    , _networkManager(networkManager)
    , _dataMonitor(dataMonitor ? dataMonitor : TerrainDataMonitor::instance())
    , _providerType(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey))
    , _mapId(UrlFactory::getQtMapIdFromProviderType(_providerType))
{
    if (!_networkManager) {
        _networkManager = new QNetworkAccessManager(this);
        QGCNetworkHelper::configureProxy(_networkManager);
    }

    // Heights decoded from tiles the cache has just deleted would outlive the correction
    (void) connect(_dataMonitor, &TerrainDataMonitor::dataVersionChanged, this, [this]() { _tiles.clear(); });
}

TerrainElevation::~TerrainElevation()
{
    for (QNetworkReply* const reply : std::as_const(_downloads)) {
        (void) disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}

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

TerrainRequest TerrainElevation::requestHeights(const QList<QGeoCoordinate>& coordinates, const QObject* context,
                                                std::function<void(const TerrainHeights& result)> done)
{
    return _addRequest(coordinates, TerrainStatus::Ok, context,
                       [done = std::move(done)](TerrainStatus status, const QList<double>& heights) {
                           done(TerrainHeights{.status = status, .heights = heights});
                       });
}

TerrainRequest TerrainElevation::requestPathHeights(const QList<QGeoCoordinate>& path, const QObject* context,
                                                    std::function<void(const TerrainPathHeights& result)> done)
{
    QList<QGeoCoordinate> coordinates;
    QList<TerrainPathHeights::Segment> segments;  // their heights are filled in by the answer
    QList<qsizetype> segmentPoints;
    for (qsizetype i = 0; i < path.count() - 1; i++) {
        const double distance = QGCGeo::geodesicDistance(path[i], path[i + 1]);
        // A very long segment has the most points interpolatePath returns, further apart
        const int pointCount = qBound(2, qCeil(distance / kPathSpacingMeters) + 1, QGCGeo::kInterpolatePathMaxPoints);
        const QList<QGeoCoordinate> points = QGCGeo::interpolatePath(path[i], path[i + 1], pointCount);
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

    return _addRequest(coordinates, status, context,
                       [done = std::move(done), segments, segmentPoints](TerrainStatus answerStatus,
                                                                         const QList<double>& heights) mutable {
                           TerrainPathHeights result{.status = answerStatus, .segments = {}};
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

TerrainRequest TerrainElevation::_addRequest(
    const QList<QGeoCoordinate>& coordinates, TerrainStatus status, const QObject* context,
    std::function<void(TerrainStatus status, const QList<double>& heights)> done)
{
    Request request;
    request.status = status;
    request.context = context;
    request.finished = std::make_shared<bool>(false);
    request.done = std::move(done);

    if (std::optional<SampleSet> sampleSet = _sampleSet(coordinates)) {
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
}

TerrainElevation::Readiness TerrainElevation::_readiness(const SampleSet& sampleSet)
{
    bool loading = false;
    for (const TerrainTile::Key& key : sampleSet.tiles) {
        if (_tiles.contains(key)) {
            continue;
        }
        if (_failedRecently(key)) {
            return Readiness::Failed;
        }
        _loadTile(key);
        if (_awaitsCheckAfterOneFailed(key)) {
            return Readiness::Failed;
        }
        loading = true;
    }
    for (const TerrainTile::Key& key : sampleSet.neighborTiles) {
        if (_tiles.contains(key)) {
            continue;
        }
        // One that has failed is done without (see TerrainSample) until it loads. It is tried
        // again, but nothing waits for that: downloads that time out one after another would
        // otherwise leave the first out of its backoff, and loading again, as the last one fails
        const bool failedBefore = _failed.contains(key);
        if (!_failedRecently(key)) {
            _loadTile(key);
        }
        if (!failedBefore && !_awaitsCheckAfterOneFailed(key)) {
            loading = true;
        }
    }
    return loading ? Readiness::Loading : Readiness::Ready;
}

QList<double> TerrainElevation::_heights(const QList<TerrainSample>& samples) const
{
    const auto tileAt = [this](const TerrainTile::Key& key) -> const TerrainTile* {
        const auto it = _tiles.constFind(key);
        return (it == _tiles.constEnd()) ? nullptr : &it.value();
    };

    QList<double> heights;
    heights.reserve(samples.count());
    for (const TerrainSample& sample : samples) {
        heights.append(sample.height(tileAt));
    }
    return heights;
}

void TerrainElevation::_loadTile(const TerrainTile::Key& key)
{
    if (_loading.contains(key)) {
        return;
    }
    _loading.insert(key);

    // Only a QtLocation map initializes the shared tile cache on its own
    getQGCMapEngine()->ensureInitialized();

    QGCFetchTileTask* const task =
        QGeoFileTileCacheQGC::createFetchTileTask(_providerType, key.x, key.y, TerrainTile::kZoom);
    (void) connect(task, &QGCFetchTileTask::tileFetched, this, [this, key](QGCCacheTile* cacheTile) {
        const std::unique_ptr<QGCCacheTile> guard(cacheTile);  // the task hands over ownership
        const std::optional<TerrainTile> tile = cacheTile ? TerrainTile::fromPng(cacheTile->img) : std::nullopt;
        if (tile) {
            _tileLoaded(key, *tile);
        } else {
            // A cached body that does not decode is a miss: failing would read it again on every try
            _fetchFromNetwork(key);
        }
    });
    (void) connect(task, &QGCMapTask::error, this, [this, key]() { _fetchFromNetwork(key); });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        _tileFailed(key, QStringLiteral("the tile cache is not available"));
    }
}

void TerrainElevation::_fetchFromNetwork(const TerrainTile::Key& key)
{
    // _loadTile starts only one load of a tile at a time (_loading), and a load queues its tile
    // here once: a tile is never queued or downloaded twice at once
    if (_dataMonitor->versionChecked()) {
        _downloadQueue.enqueue(key);
        _startDownloads();
        return;
    }

    // The cache would take the tile for one of the version it has recorded
    _awaitingVersionCheck.insert(key);
    _dataMonitor->whenVersionChecked(this, [this, key](bool versionChecked) {
        _awaitingVersionCheck.remove(key);
        _versionCheckFailed = !versionChecked;
        if (versionChecked) {
            _fetchFromNetwork(key);
        } else {
            _tileFailed(key, QStringLiteral("the terrain data version could not be checked"));
        }
    });
    if (_versionCheckFailed) {
        // No request waits for this tile any longer
        _scheduleAnswers();
    }
}

bool TerrainElevation::_awaitsCheckAfterOneFailed(const TerrainTile::Key& key) const
{
    return _versionCheckFailed && _awaitingVersionCheck.contains(key);
}

void TerrainElevation::_startDownloads()
{
    while (!_downloadQueue.isEmpty() && (_downloads.count() < kMaxConcurrentDownloads)) {
        const TerrainTile::Key key = _downloadQueue.dequeue();
        const QNetworkRequest request = QGeoTileFetcherQGC::getNetworkRequest(_mapId, key.x, key.y, TerrainTile::kZoom);
        QNetworkReply* const reply = _networkManager->get(request);
        _downloads.insert(key, reply);
        (void) connect(reply, &QNetworkReply::finished, this, [this, key, reply]() { _downloadFinished(key, reply); });
    }
}

void TerrainElevation::_downloadFinished(const TerrainTile::Key& key, QNetworkReply* reply)
{
    reply->deleteLater();
    _downloads.remove(key);

    if (reply->error() != QNetworkReply::NoError) {
        _tileFailed(key, reply->errorString());
    } else {
        const QByteArray body = reply->readAll();
        const std::optional<TerrainTile> tile = TerrainTile::fromPng(body);
        if (tile) {
            QGeoFileTileCacheQGC::cacheTile(_providerType, key.x, key.y, TerrainTile::kZoom, body,
                                            UrlFactory::getImageFormat(_providerType, body));
            _tileLoaded(key, *tile);
        } else {
            // Such as the sign-in page of a captive portal: caching it would fail every later read
            _tileFailed(key, QStringLiteral("the reply is not a terrain tile, %1 bytes").arg(body.size()));
        }
    }

    _startDownloads();
}

void TerrainElevation::_tileLoaded(const TerrainTile::Key& key, const TerrainTile& tile)
{
    _loading.remove(key);
    _failed.remove(key);
    _tiles.insert(key, tile);
    _scheduleAnswers();
}

void TerrainElevation::_tileFailed(const TerrainTile::Key& key, const QString& reason)
{
    _loading.remove(key);
    _failed.insert(key, QDateTime::currentMSecsSinceEpoch());
    if (_shouldWarnFailure()) {
        qCWarning(TerrainElevationLog) << "terrain tile" << key.x << key.y << "not loaded:" << reason;
    } else {
        qCDebug(TerrainElevationLog) << "terrain tile" << key.x << key.y << "not loaded:" << reason
                                     << "(warning suppressed)";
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
