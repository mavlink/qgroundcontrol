#include "QGCCachedTileSet.h"

#include <memory>

#include "AppMessages.h"
#include "ElevationMapProvider.h"
#include "QGCFormat.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCNetworkHelper.h"
#include "TerrainDataMonitor.h"
#include "TileServerPauses.h"

QGC_LOGGING_CATEGORY(QGCCachedTileSetLog, "MapTiles.QGCCachedTileSet")

QGCCachedTileSet::QGCCachedTileSet(const QString& name, QObject* parent)
    : QObject(parent)
    , _name(name)
{
    qCDebug(QGCCachedTileSetLog) << this;
}

QGCCachedTileSet::~QGCCachedTileSet()
{
    qCDebug(QGCCachedTileSetLog) << this;
}

QString QGCCachedTileSet::downloadStatus() const
{
    if (_defaultSet) {
        return totalTilesSizeStr();
    }

    if (_totalTileCount <= _savedTileCount) {
        return savedTileSizeStr();
    }

    return (savedTileSizeStr() + " / " + totalTilesSizeStr());
}

bool QGCCachedTileSet::elevation() const
{
    return UrlFactory::getElevationProviderTypes().contains(_type);
}

bool QGCCachedTileSet::downloadable() const
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(_type);
    return provider && provider->allowsOfflineDownload();
}

void QGCCachedTileSet::createDownloadTask()
{
    if (!downloadable()) {
        qCWarning(QGCCachedTileSetLog) << "Tiles of this map must not be downloaded for offline use:" << _type;
        return;
    }

    if (_cancelPending) {
        setDownloading(false);
        return;
    }

    if (!_downloading) {
        setErrorCount(0);
        setDownloading(true);
        _noMoreTiles = false;
    }

    if (_awaitDataVersionCheck()) {
        return;
    }

    QGCGetTileDownloadListTask* task = new QGCGetTileDownloadListTask(_id, kTileBatchSize);
    (void) connect(task, &QGCGetTileDownloadListTask::tileListFetched, this, &QGCCachedTileSet::_tileListFetched);
    if (_manager) {
        (void) connect(task, &QGCMapTask::error, _manager, &QGCMapEngineManager::taskError);
    }
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    emit totalTileCountChanged();
    emit totalTilesSizeChanged();

    _batchRequested = true;
}

bool QGCCachedTileSet::_awaitDataVersionCheck()
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(_type);
    if (!provider || !provider->hasDataVersion()) {
        return false;
    }
    TerrainDataMonitor* const monitor = _dataMonitor ? _dataMonitor : TerrainDataMonitor::instance();
    if (monitor->versionChecked()) {
        return false;
    }

    monitor->whenVersionChecked(this, [this](bool versionChecked) {
        if (versionChecked) {
            createDownloadTask();
            return;
        }
        setDownloading(false);
        if (_cancelPending) {
            return;
        }
        QGC::showAppMessage(tr("The download of \"%1\" did not start: QGroundControl could not check the version of its terrain "
                               "data, which needs an internet connection. Resume the download once connected.")
                                .arg(_name),
                            tr("Terrain Not Downloaded"));
    });
    return true;
}

void QGCCachedTileSet::resumeDownloadTask()
{
    _cancelPending = false;

    QGCUpdateTileDownloadStateTask* task = new QGCUpdateTileDownloadStateTask(_id, QGCTile::StatePending, "*");
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    createDownloadTask();
}

void QGCCachedTileSet::cancelDownloadTask()
{
    _cancelPending = true;
    if (_waitingForServer) {
        stopDownload();
    }
}

void QGCCachedTileSet::stopDownload()
{
    _cancelPending = true;

    qDeleteAll(_tilesToDownload);
    _tilesToDownload.clear();
    _requestedTiles.clear();
    _failedAttempts.clear();

    QList<QNetworkReply*> replies;
    {
        QGCMutexLocker lock(_repliesMutex);
        replies = _replies.values();
        _replies.clear();
    }
    for (QNetworkReply* const reply : replies) {
        // Disconnected first: the abort must not be taken for a failed download
        (void) disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }

    setDownloading(false);
}

void QGCCachedTileSet::_tileListFetched(const QQueue<QGCTile*>& tiles)
{
    _batchRequested = false;
    if (_cancelPending) {
        // Such as a batch that was in flight when stopDownload dropped the queue
        qDeleteAll(tiles);
        // Ends a download its user cancelled: with no reply outstanding nothing else would
        _prepareDownload();
        return;
    }
    if (tiles.size() < kTileBatchSize) {
        _noMoreTiles = true;
    }

    if (tiles.isEmpty()) {
        // Tiles of an earlier batch may still be queued, or their replies still to come
        _prepareDownload();
        return;
    }

    if (!_networkManager) {
        _networkManager = new QNetworkAccessManager(this);
        QGCNetworkHelper::configureProxy(_networkManager);
    }

    _tilesToDownload.append(tiles);
    _prepareDownload();
}

void QGCCachedTileSet::_doneWithDownload()
{
    if (_errorCount == 0) {
        setTotalTileCount(_savedTileCount);
        setTotalTileSize(_savedTileSize);

        quint32 avg = 0;
        if (_savedTileCount != 0) {
            avg = _savedTileSize / _savedTileCount;
        } else {
            qCWarning(QGCCachedTileSetLog) << "_savedTileCount=0";
        }

        setUniqueTileSize(static_cast<quint64>(_uniqueTileCount) * avg);
    }

    setDownloading(false);

    emit completeChanged();
}

QNetworkRequest QGCCachedTileSet::downloadRequest(const QGCTile& tile)
{
    const int mapId = UrlFactory::getMapIdFromProviderType(UrlFactory::providerTypeFromCacheId(tile.type));
    return UrlFactory::getNetworkRequest(mapId, tile.x, tile.y, tile.z);
}

void QGCCachedTileSet::_prepareDownload()
{
    if (_tilesToDownload.isEmpty()) {
        if (_noMoreTiles) {
            // Not while replies are still to come: the set takes what it has saved for its total
            // when it is done, and a reply that then fails would leave it looking complete
            bool repliesPending = false;
            {
                QGCMutexLocker lock(_repliesMutex);
                repliesPending = !_replies.isEmpty();
            }
            if (!repliesPending) {
                _doneWithDownload();
            }
        } else if (!_batchRequested) {
            createDownloadTask();
        }
        return;
    }

    qsizetype activeDownloads = 0;
    {
        QGCMutexLocker lock(_repliesMutex);
        activeDownloads = _replies.count();
    }
    for (qsizetype i = activeDownloads; i < kConcurrentDownloads; i++) {
        if (_tilesToDownload.isEmpty() || _waitForServer()) {
            break;
        }
        _requestNextTile();
    }
}

bool QGCCachedTileSet::_waitForServer()
{
    if (!_waitingForServer) {
        _waitingForServer = TileServerPauses::instance()->hold(_type, this, [this]() {
            _waitingForServer = false;
            if (_tilesToDownload.isEmpty()) {
                return false;
            }
            _requestNextTile();
            _prepareDownload();
            return true;
        });
        if (_waitingForServer && _cancelPending) {
            stopDownload();
        }
    }
    return _waitingForServer;
}

void QGCCachedTileSet::_requestNextTile()
{
    const std::unique_ptr<QGCTile> tile(_tilesToDownload.dequeue());
    QNetworkRequest request = downloadRequest(*tile);
    if (!request.url().isValid()) {
        qCWarning(QGCCachedTileSetLog) << "Invalid URL for tile" << tile->hash << "- skipping";
        setErrorCount(_errorCount + 1);
        return;
    }
    request.setOriginatingObject(this);
    request.setAttribute(kHashAttribute, tile->hash);

    QNetworkReply* const reply = _networkManager->get(request);
    reply->setParent(this);
    QGCNetworkHelper::ignoreSslErrorsIfNeeded(reply);
    (void) connect(reply, &QNetworkReply::finished, this, &QGCCachedTileSet::_networkReplyFinished);
    (void) connect(reply, &QNetworkReply::errorOccurred, this, &QGCCachedTileSet::_networkReplyError);
    {
        QGCMutexLocker lock(_repliesMutex);
        (void) _replies.insert(tile->hash, reply);
    }
    (void) _requestedTiles.insert(tile->hash, *tile);

    if (!_batchRequested && !_noMoreTiles && (_tilesToDownload.count() < (qsizetype{kConcurrentDownloads} * 10))) {
        createDownloadTask();
    }
}

bool QGCCachedTileSet::_requestAgain(const QString& hash, bool serverAskedToWait, bool failsForGood)
{
    const QGCTile tile = _requestedTiles.take(hash);
    if (_cancelPending || tile.hash.isEmpty()) {
        return false;
    }
    if (serverAskedToWait) {
        _tilesToDownload.prepend(new QGCTile(tile));
        return true;
    }
    if (failsForGood || (++_failedAttempts[hash] >= kMaxAttempts)) {
        (void) _failedAttempts.remove(hash);
        return false;
    }
    _tilesToDownload.append(new QGCTile(tile));
    return true;
}

void QGCCachedTileSet::_networkReplyFinished()
{
    QNetworkReply* const reply = qobject_cast<QNetworkReply*>(QObject::sender());
    if (!reply) {
        qCWarning(QGCCachedTileSetLog) << "NULL Reply";
        return;
    }
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        return;
    }

    if (!reply->isOpen()) {
        qCWarning(QGCCachedTileSetLog) << "Empty Reply";
        _forgetReply(reply);
        _prepareDownload();
        return;
    }

    const QString hash = reply->request().attribute(kHashAttribute).toString();
    if (hash.isEmpty()) {
        qCWarning(QGCCachedTileSetLog) << "Empty Hash";
        _forgetReply(reply);
        _prepareDownload();
        return;
    }

    {
        QGCMutexLocker lock(_repliesMutex);
        if (_replies.contains(hash)) {
            (void) _replies.remove(hash);
        } else {
            qCWarning(QGCCachedTileSetLog) << "Reply not in list: " << hash;
        }
    }
    qCDebug(QGCCachedTileSetLog) << "Tile fetched:" << hash;
    (void) TileServerPauses::instance()->replyFinished(_type, reply);
    (void) _requestedTiles.remove(hash);
    (void) _failedAttempts.remove(hash);

    tileDownloaded(hash, reply->readAll());
    _prepareDownload();
}

void QGCCachedTileSet::_forgetReply(const QNetworkReply* reply)
{
    QGCMutexLocker lock(_repliesMutex);
    (void) _replies.removeIf([reply](const auto& entry) { return entry.value() == reply; });
}

void QGCCachedTileSet::_tileUnusable(const QString& hash)
{
    setErrorCount(_errorCount + 1);

    QGCUpdateTileDownloadStateTask* const task = new QGCUpdateTileDownloadStateTask(_id, QGCTile::StateError, hash);
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }
}

void QGCCachedTileSet::tileDownloaded(const QString& hash, QByteArray image)
{
    if (image.isEmpty()) {
        qCWarning(QGCCachedTileSetLog) << "Empty Image";
        _tileUnusable(hash);
        return;
    }

    const QString type = UrlFactory::tileHashToType(hash);
    const SharedMapProvider mapProvider = UrlFactory::getMapProviderFromProviderType(type);
    if (!mapProvider) {
        qCWarning(QGCCachedTileSetLog) << "Invalid map provider for type:" << type;
        _tileUnusable(hash);
        return;
    }

    if (mapProvider->isRefusalImage(image)) {
        qCWarning(QGCCachedTileSetLog) << "The server refused the request for tile" << hash;
        _tileUnusable(hash);
        return;
    }

    if (mapProvider->isElevationProvider()) {
        const SharedElevationProvider elevationProvider = std::dynamic_pointer_cast<const ElevationProvider>(mapProvider);
        image = elevationProvider->serialize(image);
        if (image.isEmpty()) {
            qCWarning(QGCCachedTileSetLog) << "Failed to Serialize Terrain Tile";
            _tileUnusable(hash);
            return;
        }
    }

    const QString format = mapProvider->getImageFormat(image);
    if (format.isEmpty()) {
        qCWarning(QGCCachedTileSetLog) << "Empty Format";
        _tileUnusable(hash);
        return;
    }

    // The set can be older than the source that the tile was just downloaded from
    QGCMapEngine::cacheTile(type, UrlFactory::tileHashOfCurrentSource(hash), image, format, _id);

    QGCUpdateTileDownloadStateTask* task = new QGCUpdateTileDownloadStateTask(_id, QGCTile::StateComplete, hash);
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    setSavedTileSize(_savedTileSize + image.size());
    setSavedTileCount(_savedTileCount + 1);

    if (_savedTileCount % 10 == 0) {
        const quint32 avg = _savedTileSize / _savedTileCount;
        setTotalTileSize(static_cast<quint64>(avg) * _totalTileCount);
        setUniqueTileSize(static_cast<quint64>(avg) * _uniqueTileCount);
    }
}

void QGCCachedTileSet::_networkReplyError(QNetworkReply::NetworkError error)
{
    QNetworkReply* const reply = qobject_cast<QNetworkReply*>(QObject::sender());
    if (!reply) {
        return;
    }
    qCDebug(QGCCachedTileSetLog) << "Error fetching tile" << reply->errorString();

    const QString hash = reply->request().attribute(kHashAttribute).toString();
    if (hash.isEmpty()) {
        setErrorCount(_errorCount + 1);
        qCWarning(QGCCachedTileSetLog) << "Empty Hash";
        _forgetReply(reply);
        _prepareDownload();
        return;
    }

    {
        QGCMutexLocker lock(_repliesMutex);
        if (_replies.contains(hash)) {
            (void) _replies.remove(hash);
        } else {
            qCWarning(QGCCachedTileSetLog) << "Reply not in list:" << hash;
        }
    }

    const bool serverAskedToWait = TileServerPauses::instance()->replyFinished(_type, reply);
    if (_requestAgain(hash, serverAskedToWait, TileServerPauses::failsForGood(reply))) {
        _prepareDownload();
        return;
    }
    setErrorCount(_errorCount + 1);

    if (error != QNetworkReply::OperationCanceledError) {
        qCWarning(QGCCachedTileSetLog) << "Error:" << reply->errorString();
    }

    QGCUpdateTileDownloadStateTask* task = new QGCUpdateTileDownloadStateTask(_id, QGCTile::StateError, hash);
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    _prepareDownload();
}

void QGCCachedTileSet::setSelected(bool sel)
{
    if (sel != _selected) {
        _selected = sel;
        emit selectedChanged();
        if (_manager) {
            emit _manager->selectedCountChanged();
        }
    }
}

QString QGCCachedTileSet::errorCountStr() const
{
    return QGC::numberToString(_errorCount);
}

QString QGCCachedTileSet::totalTileCountStr() const
{
    return QGC::numberToString(_totalTileCount);
}

QString QGCCachedTileSet::totalTilesSizeStr() const
{
    return QGC::bigSizeToString(_totalTileSize);
}

QString QGCCachedTileSet::uniqueTileSizeStr() const
{
    return QGC::bigSizeToString(_uniqueTileSize);
}

QString QGCCachedTileSet::uniqueTileCountStr() const
{
    return QGC::numberToString(_uniqueTileCount);
}

QString QGCCachedTileSet::savedTileCountStr() const
{
    return QGC::numberToString(_savedTileCount);
}

QString QGCCachedTileSet::savedTileSizeStr() const
{
    return QGC::bigSizeToString(_savedTileSize);
}
