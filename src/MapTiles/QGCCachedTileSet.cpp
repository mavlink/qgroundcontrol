#include "QGCCachedTileSet.h"

#include <memory>

#include <QtGui/QImage>

#include "AppMessages.h"
#include "AppSettings.h"
#include "ElevationMapProvider.h"
#include "Fact.h"
#include "QGCCacheTile.h"
#include "QGCFormat.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCNetworkHelper.h"
#include "SettingsManager.h"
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

    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(_type);
    if (!provider->isConfigured()) {
        _stopDownload(tr("The tiles of \"%1\" cannot be downloaded: the map %2 needs an access token, account or address that is not set. "
                         "Enter it in the Maps settings, then resume the download.")
                          .arg(_name, _type),
                      tr("Map Not Downloaded"));
        return;
    }
    if (_stopIfPersistenceDisabled()) {
        return;
    }

    const QString initialSource = (!_downloading && (_savedTileCount == 0)) ? UrlFactory::sourceSuffix(_type) : QString();
    if (!_downloading) {
        setErrorCount(0);
        _missingTileCount = 0;
        _serverSendsTiles = false;
        _connectionFailures = 0;
        setDownloading(true);
        _noMoreTiles = false;
    }

    if (_awaitDataVersionCheck()) {
        return;
    }

    QGCGetTileDownloadListTask* task = new QGCGetTileDownloadListTask(_id, kTileBatchSize, initialSource);
    (void) connect(task, &QGCGetTileDownloadListTask::tileListFetched, this, [this, cancelledBefore = _cancelledDownloads](const QQueue<QGCTile*>& tiles) {
        if (_cancelledDownloads != cancelledBefore) {
            // A resumed download is given these tiles again
            qDeleteAll(tiles);
            return;
        }
        _tileListFetched(tiles);
    });
    if (_manager) {
        (void) connect(task, &QGCMapTask::error, _manager, &QGCMapEngineManager::taskError);
    }
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    _batchRequested = true;

    emit totalTileCountChanged();
    emit totalTilesSizeChanged();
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

    monitor->whenVersionChecked(this, [this, cancelledBefore = _cancelledDownloads](bool versionChecked) {
        if (_cancelledDownloads != cancelledBefore) {
            return;
        }
        if (versionChecked) {
            createDownloadTask();
            return;
        }
        setDownloading(false);
        QGC::showAppMessage(tr("The download of \"%1\" did not start: QGroundControl could not check the version of its terrain "
                               "data, which needs an internet connection. Resume the download once connected.")
                                .arg(_name),
                            tr("Terrain Not Downloaded"));
    });
    return true;
}

void QGCCachedTileSet::resumeDownloadTask()
{
    if (_downloading) {
        return;
    }

    // Also the tiles that a cancelled download was given, which the tile cache takes for being downloaded
    QGCUpdateTileDownloadStateTask* task = new QGCUpdateTileDownloadStateTask(_id, QGCTile::StatePending, "*");
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }

    createDownloadTask();
}

void QGCCachedTileSet::cancelDownloadTask()
{
    _cancelledDownloads++;
    _batchRequested = false;
    _pendingSaves = 0;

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

    _setWaitingForServer(false);
    setDownloading(false);
}

void QGCCachedTileSet::_stopDownload(const QString& reason, const QString& title)
{
    cancelDownloadTask();
    QGC::showAppMessage(reason, title);
}

bool QGCCachedTileSet::_stopIfPersistenceDisabled()
{
    if (!SettingsManager::instance()->appSettings()->disableAllPersistence()->rawValue().toBool()) {
        return false;
    }
    _stopDownload(
        tr("The tiles of \"%1\" cannot be saved, because QGroundControl is set to save no data. Resume the download once it may save data.").arg(_name), tr("Map Not Downloaded"));
    return true;
}

void QGCCachedTileSet::_tileListFetched(const QQueue<QGCTile*>& tiles)
{
    _batchRequested = false;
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

void QGCCachedTileSet::_settleMissingTiles()
{
    if (_missingTileCount == 0) {
        return;
    }

    // Not judged by the saved tiles, which can be from before the set was created
    if (!_serverSendsTiles) {
        qCWarning(QGCCachedTileSetLog) << "The server has none of the tiles it was asked for:" << _name;
        setErrorCount(_errorCount + _missingTileCount);
        return;
    }

    QGCDropMissingTilesTask* const task = new QGCDropMissingTilesTask(_id);
    if (_manager) {
        (void) connect(task, &QGCMapTask::error, _manager, &QGCMapEngineManager::taskError);
    }
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }
    setTotalTileCount(_totalTileCount - qMin(_missingTileCount, _totalTileCount));
}

void QGCCachedTileSet::_checkServerWithSavedTile()
{
    QGCGetSavedTileTask* const task = new QGCGetSavedTileTask(_id);
    (void) connect(task, &QGCGetSavedTileTask::savedTileFetched, this, [this, cancelledBefore = _cancelledDownloads](const QGCTile& tile) {
        if (_cancelledDownloads == cancelledBefore) {
            _requestSavedTile(tile);
        }
    });
    (void) connect(task, &QGCMapTask::error, this, [this, cancelledBefore = _cancelledDownloads]() {
        if (_cancelledDownloads == cancelledBefore) {
            _doneWithDownload();
        }
    });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        if (_downloading) {  // unless the task has already reported the error
            _doneWithDownload();
        }
    }
}

void QGCCachedTileSet::_requestSavedTile(const QGCTile& tile)
{
    const QNetworkRequest request = downloadRequest(tile);
    if (request.url().isEmpty() || !request.url().isValid()) {
        _doneWithDownload();
        return;
    }

    QNetworkReply* const reply = _networkManager->get(request);
    reply->setParent(this);
    QGCNetworkHelper::ignoreSslErrorsIfNeeded(reply);
    {
        // Listed for cancelDownloadTask()
        QGCMutexLocker lock(_repliesMutex);
        (void) _replies.insert(tile.hash, reply);
    }
    (void) connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        _forgetReply(reply);
        (void) TileServerPauses::instance()->replyFinished(_type, reply);
        const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(_type);
        const QByteArray image = (reply->error() == QNetworkReply::NoError) ? reply->readAll() : QByteArray();
        // Terrain has its format only once it is serialized
        _serverSendsTiles = provider && !image.isEmpty() && !provider->isRefusalImage(image) && (provider->isElevationProvider() || !provider->getImageFormat(image).isEmpty());
        _doneWithDownload();
    });
}

void QGCCachedTileSet::_doneWithDownload()
{
    _settleMissingTiles();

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
    // Cancelled by a receiver of a signal that the caller emitted
    if (!_downloading) {
        return;
    }

    if (_tilesToDownload.isEmpty()) {
        if (_noMoreTiles) {
            // Not while replies or saves are still to come: the set takes what it has saved for its total
            // when it is done, and one that then fails would leave it looking complete
            bool tilesPending = (_pendingSaves > 0);
            {
                QGCMutexLocker lock(_repliesMutex);
                tilesPending = tilesPending || !_replies.isEmpty();
            }
            if (!tilesPending) {
                if ((_missingTileCount > 0) && !_serverSendsTiles && (_savedTileCount > 0)) {
                    _checkServerWithSavedTile();
                } else {
                    _doneWithDownload();
                }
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
    while ((activeDownloads < kConcurrentDownloads) && !_tilesToDownload.isEmpty() && !_waitForServer()) {
        if (_requestNextTile()) {
            activeDownloads++;
        }
    }
    if ((activeDownloads == 0) && _tilesToDownload.isEmpty()) {
        // None of the tiles had an address, so no reply will make the download go on
        _prepareDownload();
    }
}

bool QGCCachedTileSet::_waitForServer()
{
    TileServerPauses* const pauses = TileServerPauses::instance();
    if (!_requestHeld) {
        _requestHeld = pauses->hold(_type, this, [this]() {
            _requestHeld = false;
            _setWaitingForServer(false);
            if (_tilesToDownload.isEmpty()) {
                return false;
            }
            (void) _requestNextTile();
            _prepareDownload();
            return true;
        });
    }
    // Requests that take their turns after a pause are held as well, but the download goes on
    _setWaitingForServer(_requestHeld && pauses->paused(_type));
    return _requestHeld;
}

void QGCCachedTileSet::_setWaitingForServer(bool waiting)
{
    if (waiting != _waitingForServer) {
        _waitingForServer = waiting;
        emit waitingForServerChanged();
    }
}

bool QGCCachedTileSet::_requestNextTile()
{
    const std::unique_ptr<QGCTile> tile(_tilesToDownload.dequeue());
    if (tile->hash != UrlFactory::tileHashOfCurrentSource(tile->hash)) {
        _stopDownload(
            tr("The map source for \"%1\" changed. Restore the original source in Maps settings before resuming, or create a new tile set.").arg(_name), tr("Map Download Paused"));
        return false;
    }
    QNetworkRequest request = downloadRequest(*tile);
    if (!request.url().isValid()) {
        const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(_type);
        if (request.url().isEmpty() && provider && provider->isConfigured()) {
            // Outside the area of the map
            _tileMissing(tile->hash);
        } else {
            qCWarning(QGCCachedTileSetLog) << "Invalid URL for tile" << tile->hash << "- skipping";
            _tileUnusable(tile->hash);
        }
        return false;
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
    return true;
}

bool QGCCachedTileSet::_requestAgain(const QString& hash, bool serverAskedToWait, bool failsForGood)
{
    const QGCTile tile = _requestedTiles.take(hash);
    if (tile.hash.isEmpty()) {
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
    _connectionFailures = 0;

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
    _updateTileState(hash, QGCTile::StateError);
}

void QGCCachedTileSet::_tileMissing(const QString& hash)
{
    _missingTileCount++;
    _updateTileState(hash, QGCTile::StateMissing);
}

void QGCCachedTileSet::_updateTileState(const QString& hash, QGCTile::TileState state)
{
    QGCUpdateTileDownloadStateTask* const task = new QGCUpdateTileDownloadStateTask(_id, state, hash);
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
    // A map cannot show it, and offline has no other to ask for
    if (!mapProvider->isElevationProvider() && QImage::fromData(image).isNull()) {
        qCWarning(QGCCachedTileSetLog) << "Damaged image for tile" << hash;
        _tileUnusable(hash);
        return;
    }

    if (_stopIfPersistenceDisabled()) {
        return;
    }
    _serverSendsTiles = true;
    _saveTile(type, hash, image, format);
}

void QGCCachedTileSet::_saveTile(const QString& type, const QString& hash, const QByteArray& image, const QString& format)
{
    QGCSaveTileTask* const task = new QGCSaveTileTask(new QGCCacheTile(hash, image, format, type, _id));
    (void) connect(task, &QGCSaveTileTask::tileSaved, this, [this, size = image.size(), cancelledBefore = _cancelledDownloads]() {
        // Also after a cancelled download, whose resumption does not ask for the tile again
        _tileSaved(size);
        if (_cancelledDownloads != cancelledBefore) {
            emit completeChanged();
        } else if (--_pendingSaves == 0) {
            _prepareDownload();
        }
    });
    const auto saveFailed = [this, cancelledBefore = _cancelledDownloads]() {
        // The next tiles would most likely fail as well. This one stays on the download list.
        if (_cancelledDownloads == cancelledBefore) {
            _stopDownload(tr("The download of \"%1\" stopped: a tile could not be saved. Check that there is free storage space, then resume the download.").arg(_name),
                          tr("Map Download Stopped"));
        }
    };
    (void) connect(task, &QGCMapTask::error, this, saveFailed);

    _pendingSaves++;
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        saveFailed();  // does nothing if the task has already reported the error
    }
}

void QGCCachedTileSet::_tileSaved(qsizetype size)
{
    setSavedTileSize(_savedTileSize + size);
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

    // Network and proxy errors come before those of an answer (QNetworkReply::NetworkError)
    _connectionFailures = (error < QNetworkReply::ContentAccessDenied) ? (_connectionFailures + 1) : 0;
    if (_connectionFailures >= kMaxConnectionFailures) {
        qCDebug(QGCCachedTileSetLog) << "Connection lost:" << reply->errorString();
        _stopDownload(
            tr("The download of \"%1\" stopped: QGroundControl cannot reach the server of its map. Resume the download once connected.").arg(_name), tr("Map Download Stopped"));
        return;
    }

    const bool serverAskedToWait = TileServerPauses::instance()->replyFinished(_type, reply);
    if (_requestAgain(hash, serverAskedToWait, TileServerPauses::failsForGood(reply))) {
        _prepareDownload();
        return;
    }
    if (TileServerPauses::hasNoTile(reply)) {
        _tileMissing(hash);
    } else {
        if (error != QNetworkReply::OperationCanceledError) {
            qCWarning(QGCCachedTileSetLog) << "Error:" << reply->errorString();
        }
        _tileUnusable(hash);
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
