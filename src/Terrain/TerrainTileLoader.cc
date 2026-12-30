#include "TerrainTileLoader.h"

#include <memory>

#include <QtCore/QHashFunctions>
#include <QtGui/QImage>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCNetworkHelper.h"
#include "TerrainDataMonitor.h"
#include "TileServerPauses.h"

TerrainTileLoader::TerrainTileLoader(QObject* parent, QNetworkAccessManager* networkManager, TerrainDataMonitor* dataMonitor, int maxConcurrentDownloads)
    : QObject(parent)
    , _networkManager(networkManager)
    , _dataMonitor(dataMonitor ? dataMonitor : TerrainDataMonitor::instance())
    , _providerType(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey))
    , _mapId(UrlFactory::getMapIdFromProviderType(_providerType))
    , _maxConcurrentDownloads(maxConcurrentDownloads)
{
    if (!_networkManager) {
        _networkManager = new QNetworkAccessManager(this);
        QGCNetworkHelper::configureProxy(_networkManager);
    }

    getQGCMapEngine()->ensureInitialized();
}

TerrainTileLoader::~TerrainTileLoader()
{
    for (QNetworkReply* const reply : std::as_const(_downloads)) {
        (void) disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}

void TerrainTileLoader::load(const TileKey& key)
{
    // Wanted again before the cancelled load came to an end: it goes on
    (void) _cancelled.remove(key);

    if (_loading.contains(key)) {
        return;
    }
    (void) _loading.insert(key);

    if (_mapId < 0) {
        // Answered later, as every load is
        (void) QMetaObject::invokeMethod(this, [this, key]() { _failLoad(key, QStringLiteral("the terrain provider is not registered")); }, Qt::QueuedConnection);
        return;
    }

    QGCFetchTileTask* const task = QGCMapEngine::createFetchTileTask(_providerType, key.x, key.y, key.zoom);
    (void) connect(task, &QGCFetchTileTask::tileFetched, this, [this, key](QGCCacheTile* cacheTile) {
        const std::unique_ptr<QGCCacheTile> guard(cacheTile);  // the task hands over ownership
        const QImage image = cacheTile ? QGCTerrainElevationProvider::decodeTileImage(cacheTile->img) : QImage();
        if (!image.isNull()) {
            _finishLoad(key, image);
        } else {
            // A cached body that is no tile is a miss, not a failure: failing would read it again
            // on every try. The fetched tile replaces the entry (the tile cache saves an upsert).
            _fetchFromNetwork(key);
        }
    });
    (void) connect(task, &QGCMapTask::error, this, [this, key]() { _fetchFromNetwork(key); });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        // Answered later, as every load is
        (void) QMetaObject::invokeMethod(this, [this, key]() { _failLoad(key, QStringLiteral("the tile cache is not available")); }, Qt::QueuedConnection);
    }
}

void TerrainTileLoader::cancel(const TileKey& key)
{
    if (!_loading.contains(key)) {
        return;
    }

    if (_downloadQueue.removeOne(key)) {
        (void) _loading.remove(key);
    } else if (QNetworkReply* const reply = _downloads.take(key)) {
        (void) disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
        (void) _loading.remove(key);
        _startDownloads();
    } else {
        // The cache or the version check has yet to answer: the load ends there, unanswered
        (void) _cancelled.insert(key);
    }
}

bool TerrainTileLoader::blockedOnFailedVersionCheck(const TileKey& key) const
{
    return _versionCheckFailed && _awaitingVersionCheck.contains(key);
}

void TerrainTileLoader::_fetchFromNetwork(const TileKey& key)
{
    if (_cancelled.remove(key)) {
        (void) _loading.remove(key);
        return;
    }

    // load() starts only one load of a tile at a time (_loading), and a load queues its tile here
    // once: a tile is never queued or downloaded twice at once
    if (_dataMonitor->versionChecked()) {
        _downloadQueue.enqueue(key);
        _startDownloads();
        return;
    }

    // The cache would take the tile for one of the version it has recorded
    (void) _awaitingVersionCheck.insert(key);
    _dataMonitor->whenVersionChecked(this, [this, key](bool versionChecked) {
        (void) _awaitingVersionCheck.remove(key);
        _versionCheckFailed = !versionChecked;
        if (versionChecked) {
            _fetchFromNetwork(key);
        } else {
            _failLoad(key, QStringLiteral("the terrain data version could not be checked"));
        }
    });
    if (_versionCheckFailed) {
        emit tileBlockedOnVersionCheck(key);
    }
}

void TerrainTileLoader::_startDownloads()
{
    while (!_downloadQueue.isEmpty() && (_downloads.count() < _maxConcurrentDownloads)) {
        const TileKey key = _downloadQueue.dequeue();
        // Not held until the pause ends: a query of terrain heights waits for the answer
        if (TileServerPauses::instance()->paused(_providerType)) {
            _failLoad(key, QStringLiteral("the terrain server asked to wait"));
            continue;
        }
        const QNetworkRequest request = UrlFactory::getNetworkRequest(_mapId, key.x, key.y, key.zoom);
        QNetworkReply* const reply = _networkManager->get(request);
        (void) _downloads.insert(key, reply);
        (void) connect(reply, &QNetworkReply::finished, this, [this, key, reply]() { _downloadFinished(key, reply); });
    }
}

void TerrainTileLoader::_downloadFinished(const TileKey& key, QNetworkReply* reply)
{
    reply->deleteLater();
    (void) _downloads.remove(key);
    (void) TileServerPauses::instance()->replyFinished(_providerType, reply);

    if (reply->error() != QNetworkReply::NoError) {
        _failLoad(key, reply->errorString());
    } else {
        const QByteArray body = reply->readAll();
        const QImage image = QGCTerrainElevationProvider::decodeTileImage(body);
        if (!image.isNull()) {
            QGCMapEngine::cacheTile(_providerType, key.x, key.y, key.zoom, body, UrlFactory::getImageFormat(_providerType, body));
            _finishLoad(key, image);
        } else {
            // Such as the sign-in page of a captive portal: caching it would fail every later read
            _failLoad(key, QStringLiteral("the reply is not a terrain tile, %1 bytes").arg(body.size()));
        }
    }

    _startDownloads();
}

void TerrainTileLoader::_finishLoad(const TileKey& key, const QImage& image)
{
    (void) _loading.remove(key);
    if (!_cancelled.remove(key)) {
        emit tileLoaded(key, image);
    }
}

void TerrainTileLoader::_failLoad(const TileKey& key, const QString& reason)
{
    (void) _loading.remove(key);
    if (!_cancelled.remove(key)) {
        emit tileFailed(key, reason);
    }
}

size_t qHash(const TerrainTileLoader::TileKey& key, size_t seed) noexcept
{
    return qHashMulti(seed, key.x, key.y, key.zoom);
}
