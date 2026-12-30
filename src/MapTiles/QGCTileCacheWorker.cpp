#include "QGCTileCacheWorker.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>

#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCLoggingCategory.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileCacheDatabase.h"

QGC_LOGGING_CATEGORY(QGCTileCacheWorkerLog, "MapTiles.QGCTileCacheWorker")

#ifdef QGC_UNITTEST_BUILD
std::function<QGCCacheTile*(const QString&)> QGCCacheWorker::_unitTestTileGenerator;

void QGCCacheWorker::setUnitTestTileGenerator(std::function<QGCCacheTile*(const QString& hash)> generator)
{
    _unitTestTileGenerator = std::move(generator);
}
#endif

QGCCacheWorker::QGCCacheWorker(QObject* parent)
    : QThread(parent)
{
    qCDebug(QGCTileCacheWorkerLog) << this;
}

QGCCacheWorker::~QGCCacheWorker()
{
    stop();
    wait();
    qCDebug(QGCTileCacheWorkerLog) << this;
}

void QGCCacheWorker::stop()
{
    _stopRequested = true;
    QGCMutexLocker lock(_taskQueueMutex);
    qDeleteAll(_taskQueue);
    _taskQueue.clear();
    lock.unlock();

    if (isRunning()) {
        _waitc.wakeAll();
    }
}

bool QGCCacheWorker::enqueueTask(QGCMapTask* task)
{
    if (!_dbValid && !isRunning() && (task->type() != QGCMapTask::TaskType::taskInit)) {
        task->setError(tr("Database Not Initialized"));
        task->deleteLater();
        return false;
    }

    QGCMutexLocker lock(_taskQueueMutex);
    _taskQueue.enqueue(task);
    lock.unlock();

    if (isRunning()) {
        _waitc.wakeAll();
    } else {
        // Reset before starting: clearing it in run() could discard a stop() issued before the thread runs
        _stopRequested = false;
        start(QThread::NormalPriority);
    }

    return true;
}

void QGCCacheWorker::run()
{
    _database = std::make_unique<QGCTileCacheDatabase>(_databasePath);

    if (!_database->init()) {
        qCWarning(QGCTileCacheWorkerLog) << "Failed To Init Database";
        _database.reset();

        QGCMutexLocker lock(_taskQueueMutex);
        for (QGCMapTask* orphan : _taskQueue) {
            orphan->setError(tr("Database Init Failed"));
            orphan->deleteLater();
        }
        _taskQueue.clear();
        return;
    }

    if (_database->isValid()) {
        if (_database->connectDB()) {
            _database->deleteBingNoTileTiles();
            _database->adoptTilesWithoutSource(_sourceSuffixes);
            emit importedAttributionsRead(_database->importedAttributions());
        }
    }

    _dbValid = _database->isValid();
    // Opening the cache can have deleted tiles, and an earlier run can have quit with pages left to release
    _releasePending = true;

    const QStringList retiredTileSets = _database->retiredTileSetsDeleted();
    if (!retiredTileSets.isEmpty()) {
        emit retiredTileSetsDeleted(retiredTileSets);
    }

    _updateTimer.start();

    QGCMutexLocker lock(_taskQueueMutex);
    while (!_stopRequested) {
        if (!_taskQueue.isEmpty()) {
            QGCMapTask* const task = _taskQueue.dequeue();
            lock.unlock();
            const bool pruning = task->type() == QGCMapTask::TaskType::taskPruneCache;
            _runTask(task);
            lock.relock();
            task->deleteLater();

            const qsizetype count = _taskQueue.count();
            if (count > 100) {
                _updateTimeout = kLongTimeoutMs;
            } else if (count < 25) {
                _updateTimeout = kShortTimeoutMs;
            }

            // Pruning reports its own totals on success. Reporting unchanged totals on failure queues another prune.
            if (!pruning && ((count == 0) || _updateTimer.hasExpired(_updateTimeout))) {
                if (_database && _database->isValid()) {
                    lock.unlock();
                    _emitTotals();
                    lock.relock();
                }
            }
        } else if (_releasePending) {
            // While there is nothing else to do, and in batches: a task queued meanwhile waits for one batch
            lock.unlock();
            _releasePending = _database && _database->isValid() && (_database->releaseFreePages(kReleaseBatchPages) > 0);
            lock.relock();
        } else {
            (void) _taskQueueMutex.wait(_waitc, QDeadlineTimer(5000));
        }
    }

    for (QGCMapTask* orphan : _taskQueue) {
        orphan->setError(tr("Worker shutting down"));
        orphan->deleteLater();
    }
    _taskQueue.clear();
    lock.unlock();

    _dbValid = false;
    if (_database) {
        _database->disconnectDB();
        _database.reset();
    }
}

void QGCCacheWorker::_runTask(QGCMapTask* task)
{
    switch (task->type()) {
    case QGCMapTask::TaskType::taskInit:
        break;
    case QGCMapTask::TaskType::taskCacheTile:
        _saveTile(task);
        break;
    case QGCMapTask::TaskType::taskFetchTile:
        _getTile(task);
        break;
    case QGCMapTask::TaskType::taskFetchTileSets:
        _getTileSets(task);
        break;
    case QGCMapTask::TaskType::taskCreateTileSet:
        _createTileSet(task);
        break;
    case QGCMapTask::TaskType::taskGetTileDownloadList:
        _getTileDownloadList(task);
        break;
    case QGCMapTask::TaskType::taskUpdateTileDownloadState:
        _updateTileDownloadState(task);
        break;
    case QGCMapTask::TaskType::taskDropMissingTiles:
        _dropMissingTiles(task);
        break;
    case QGCMapTask::TaskType::taskGetSavedTile:
        _getSavedTile(task);
        break;
    case QGCMapTask::TaskType::taskDeleteTileSet:
        _deleteTileSet(task);
        break;
    case QGCMapTask::TaskType::taskRenameTileSet:
        _renameTileSet(task);
        break;
    case QGCMapTask::TaskType::taskPruneCache:
        _pruneCache(task);
        break;
    case QGCMapTask::TaskType::taskClearCache:
        _clearCache(task);
        break;
    case QGCMapTask::TaskType::taskExport:
        _exportSets(task);
        break;
    case QGCMapTask::TaskType::taskImport:
        _importSets(task);
        break;
    case QGCMapTask::TaskType::taskUpdateDataVersion:
        _updateDataVersion(task);
        break;
    default:
        qCWarning(QGCTileCacheWorkerLog) << "given unhandled task type" << task->type();
        break;
    }
}

bool QGCCacheWorker::_testTask(QGCMapTask* mtask)
{
    if (!_database || !_database->isValid()) {
        mtask->setError("No Cache Database");
        return false;
    }

    return true;
}

void QGCCacheWorker::_emitTotals()
{
    TotalsResult t = _database->computeTotals();
    emit updateTotals(t.totalCount, t.totalSize, t.defaultCount, t.defaultSize);
    _updateTimer.restart();
}

void QGCCacheWorker::_saveTile(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCSaveTileTask* task = static_cast<QGCSaveTileTask*>(mtask);
    if (!_database->saveTile(task->tile()->hash, task->tile()->format, task->tile()->img, task->tile()->type, task->tile()->tileSet)) {
        mtask->setError("Error saving tile to cache");
        return;
    }
    task->setTileSaved();
}

void QGCCacheWorker::_getTile(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCFetchTileTask* task = static_cast<QGCFetchTileTask*>(mtask);
    auto tile = _database->getTile(task->hash());
    if (tile) {
        const bool missing = tile->missing;
        task->setTileFetched(tile.release());
        // After the map has its tile, which need not wait for the write
        if (!missing) {
            _database->markTileUsed(task->hash());
        }
        return;
    }

    // Under unit tests a cache miss consults the synthetic tile generator instead of
    // erroring, so tile consumers never fall back to real network fetches (late
    // replies race UI teardown and crash). See UnitTestTileGenerator.
#ifdef QGC_UNITTEST_BUILD
    if (_unitTestTileGenerator) {
        QGCCacheTile* const generated = _unitTestTileGenerator(task->hash());
        if (generated) {
            task->setTileFetched(generated);
            return;
        }
    }
#endif

    task->setError("Tile not in cache database");
}

void QGCCacheWorker::_getTileSets(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCFetchTileSetTask* task = static_cast<QGCFetchTileSetTask*>(mtask);
    const QList<TileSetRecord> records = _database->getTileSets();

    for (const auto& rec : records) {
        QGCCachedTileSet* set = new QGCCachedTileSet(rec.name);
        set->blockSignals(true);

        set->setId(rec.setID);
        set->setType(UrlFactory::providerTypeFromCacheId(rec.type));
        // By its permanent id, as a map can have another name than when the set was saved
        set->setMapTypeStr(set->type().isEmpty() ? rec.mapTypeStr : set->type());
        set->setTopleftLat(rec.topleftLat);
        set->setTopleftLon(rec.topleftLon);
        set->setBottomRightLat(rec.bottomRightLat);
        set->setBottomRightLon(rec.bottomRightLon);
        set->setMinZoom(rec.minZoom);
        set->setMaxZoom(rec.maxZoom);
        set->setTotalTileCount(rec.numTiles);
        set->setDefaultSet(rec.defaultSet);
        set->setCreationDate(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(rec.date)));

        const SetTotalsResult totals = _database->computeSetTotals(rec.setID, rec.defaultSet, rec.numTiles, set->type());
        set->setSavedTileCount(totals.savedTileCount);
        set->setSavedTileSize(totals.savedTileSize);
        set->setTotalTileSize(totals.totalTileSize);
        set->setUniqueTileCount(totals.uniqueTileCount);
        set->setUniqueTileSize(totals.uniqueTileSize);

        set->blockSignals(false);
        (void) set->moveToThread(QCoreApplication::instance()->thread());
        task->setTileSetFetched(set);
    }
}

void QGCCacheWorker::_createTileSet(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCCreateTileSetTask* task = static_cast<QGCCreateTileSetTask*>(mtask);
    const auto setID = _database->createTileSet(
        task->tileSet()->name(), task->tileSet()->mapTypeStr(), task->tileSet()->topleftLat(), task->tileSet()->topleftLon(), task->tileSet()->bottomRightLat(),
        task->tileSet()->bottomRightLon(), task->tileSet()->minZoom(), task->tileSet()->maxZoom(), task->tileSet()->type(), task->tileSet()->totalTileCount(),
        task->sourceSuffix());

    if (!setID.has_value()) {
        mtask->setError("Error saving tile set");
        return;
    }

    task->tileSet()->blockSignals(true);
    task->tileSet()->setId(setID.value());

    const SetTotalsResult totals = _database->computeSetTotals(setID.value(), task->tileSet()->defaultSet(), task->tileSet()->totalTileCount(), task->tileSet()->type());
    task->tileSet()->setSavedTileCount(totals.savedTileCount);
    task->tileSet()->setSavedTileSize(totals.savedTileSize);
    task->tileSet()->setTotalTileSize(totals.totalTileSize);
    task->tileSet()->setUniqueTileCount(totals.uniqueTileCount);
    task->tileSet()->setUniqueTileSize(totals.uniqueTileSize);
    task->tileSet()->blockSignals(false);

    task->setTileSetSaved();
}

void QGCCacheWorker::_getTileDownloadList(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCGetTileDownloadListTask* task = static_cast<QGCGetTileDownloadListTask*>(mtask);
    const QList<QGCTile> tileValues = _database->getTileDownloadList(task->setID(), task->count(), task->initialSource());
    QQueue<QGCTile*> tiles;
    for (const auto& t : tileValues) {
        tiles.enqueue(new QGCTile(t));
    }
    task->setTileListFetched(tiles);
}

void QGCCacheWorker::_updateTileDownloadState(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCUpdateTileDownloadStateTask* task = static_cast<QGCUpdateTileDownloadStateTask*>(mtask);
    bool ok;
    if (task->hash() == QStringLiteral("*")) {
        ok = _database->updateAllTileDownloadStates(task->setID(), static_cast<int>(task->state()));
    } else {
        ok = _database->updateTileDownloadState(task->setID(), static_cast<int>(task->state()), task->hash());
    }
    if (!ok) {
        mtask->setError("Error updating tile download state");
    }
}

void QGCCacheWorker::_dropMissingTiles(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    const QGCDropMissingTilesTask* const task = static_cast<QGCDropMissingTilesTask*>(mtask);
    if (!_database->dropMissingTiles(task->setID())) {
        mtask->setError("Error updating the number of tiles of a tile set");
    }
}

void QGCCacheWorker::_getSavedTile(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCGetSavedTileTask* const task = static_cast<QGCGetSavedTileTask*>(mtask);
    const std::optional<QGCTile> tile = _database->getSavedTile(task->setID());
    if (!tile) {
        mtask->setError("No saved tile in the tile set");
        return;
    }
    task->setSavedTileFetched(*tile);
}

void QGCCacheWorker::_pruneCache(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCPruneCacheTask* task = static_cast<QGCPruneCacheTask*>(mtask);
    if (!_database->pruneCache(task->amount())) {
        mtask->setError("Error pruning cache");
        return;
    }
    _releasePending = true;
    task->setPruned();
    _emitTotals();
}

void QGCCacheWorker::_deleteTileSet(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCDeleteTileSetTask* task = static_cast<QGCDeleteTileSetTask*>(mtask);
    if (!_database->deleteTileSet(task->setID())) {
        mtask->setError("Error deleting tile set");
        return;
    }
    _releasePending = true;
    emit importedAttributionsRead(_database->importedAttributions());
    _emitTotals();
    task->setTileSetDeleted();
}

void QGCCacheWorker::_renameTileSet(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCRenameTileSetTask* task = static_cast<QGCRenameTileSetTask*>(mtask);
    if (!_database->renameTileSet(task->setID(), task->newName())) {
        task->setError("Error renaming tile set");
    }
}

void QGCCacheWorker::_clearCache(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCClearCacheTask* task = static_cast<QGCClearCacheTask*>(mtask);
    if (!_database->deleteCachedTiles()) {
        mtask->setError("Error clearing cache database");
        return;
    }
    _releasePending = true;
    task->setCacheCleared();
}

void QGCCacheWorker::_updateDataVersion(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCUpdateDataVersionTask* task = static_cast<QGCUpdateDataVersionTask*>(mtask);
    QList<DeletedTileSet> deletedSets;
    const std::optional<bool> tilesDeleted = _database->updateDataVersion(task->mapType(), task->version(), &deletedSets);
    if (!tilesDeleted) {
        mtask->setError("Error updating a data version");
        return;
    }
    if (*tilesDeleted) {
        _releasePending = true;
        _emitTotals();
    }
    QList<quint64> deletedSetIDs;
    QStringList deletedSetNames;
    for (const DeletedTileSet& set : deletedSets) {
        deletedSetIDs.append(set.setID);
        deletedSetNames.append(set.name);
    }
    task->setVersionUpdated(*tilesDeleted, deletedSetIDs, deletedSetNames);
}

void QGCCacheWorker::_importSets(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCImportTileTask* task = static_cast<QGCImportTileTask*>(mtask);
    auto progress = [task](int pct) { task->setProgress(pct); };

    DatabaseResult result;
    if (QGCTileCacheDatabase::isMBTiles(task->path())) {
        // A file named by its extension alone has no name to give the set
        const QString fileName = QFileInfo(task->path()).completeBaseName();
        result = _database->importMBTiles(task->path(), fileName.isEmpty() ? QStringLiteral("MBTiles") : fileName, task->replace(), progress);
    } else if (task->replace()) {
        result = _database->importSetsReplace(task->path(), progress);
    } else {
        result = _database->importSetsMerge(task->path(), progress);
    }

    _dbValid = _database->isValid();
    _releasePending = true;

    // Also for a refused file, which can hold nothing else
    if ((result.tilesLeftOut > 0) || !result.setsLeftOut.isEmpty()) {
        task->setTilesLeftOut(result.tilesLeftOut, result.setsLeftOut);
    }

    if (!result.success) {
        task->setError(result.errorString);
        return;
    }

    if (_database->isValid()) {
        _database->adoptTilesWithoutSource(task->sourceSuffixes());
        emit importedAttributionsRead(_database->importedAttributions());
    }

    if (task->replace() && _database->isValid()) {
        QSettings settings;
        settings.remove(QLatin1String(QGCTileCacheDatabase::kBingNoTileDoneKey));
        _database->deleteBingNoTileTiles();
    }

    task->setImportCompleted(result.importedTypes);
}

void QGCCacheWorker::_exportSets(QGCMapTask* mtask)
{
    if (!_testTask(mtask)) {
        return;
    }

    QGCExportTileTask* task = static_cast<QGCExportTileTask*>(mtask);

    auto progress = [task](int pct) { task->setProgress(pct); };
    DatabaseResult result = _database->exportSets(task->sets(), task->path(), progress);

    if (!result.success) {
        task->setError(result.errorString);
        return;
    }

    task->setExportCompleted();
}
