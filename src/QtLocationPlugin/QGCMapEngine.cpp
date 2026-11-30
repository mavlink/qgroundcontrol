#include "QGCMapEngine.h"

#include <QtCore/QApplicationStatic>

#include "QGCApplication.h"
#include "QGCCachedTileSet.h"
#include "QGCCacheTile.h"
#include "QGCLoggingCategory.h"
#include "QGCMapTasks.h"
#include "QGCTile.h"
#include "QGCTileCacheWorker.h"
#include "QGCTileSet.h"
#include "QGeoFileTileCacheQGC.h"

QGC_LOGGING_CATEGORY(QGCMapEngineLog, "QtLocationPlugin.QGCMapEngine")

Q_APPLICATION_STATIC(QGCMapEngine, _mapEngine);

QGCMapEngine *getQGCMapEngine()
{
    return QGCMapEngine::instance();
}

QGCMapEngine::QGCMapEngine(QObject *parent)
    : QObject(parent)
{
    qCDebug(QGCMapEngineLog) << this;

    (void) qRegisterMetaType<QGCMapTask::TaskType>("QGCMapTask::TaskType");
    (void) qRegisterMetaType<QGCTile>("QGCTile");
    (void) qRegisterMetaType<QGCTile*>("QGCTile*");
    (void) qRegisterMetaType<QList<QGCTile*>>("QList<QGCTile*>");
    (void) qRegisterMetaType<QGCTileSet>("QGCTileSet");
    (void) qRegisterMetaType<QGCTileSet*>("QGCTileSet*");
    (void) qRegisterMetaType<QGCCacheTile>("QGCCacheTile");
    (void) qRegisterMetaType<QGCCacheTile*>("QGCCacheTile*");
}

QGCMapEngine::~QGCMapEngine()
{
    shutdown();

    qCDebug(QGCMapEngineLog) << this;
}

void QGCMapEngine::shutdown()
{
    // Tear down whenever a worker exists, even if init() failed partway and
    // cleared m_initialized - otherwise the worker thread would leak.
    if (m_worker) {
        (void) disconnect(m_worker);
        m_worker->stop();
        (void) m_worker->wait();
        delete m_worker;
        m_worker = nullptr;
    }
    m_initialized = false;
}

void QGCMapEngine::close()
{
    m_closed = true;
    shutdown();
}

void QGCMapEngine::closeInstance()
{
    // The application static is destroyed only after QCoreApplication, too late for the worker's
    // database teardown; don't create the engine just to close it.
    if (_mapEngine.exists()) {
        _mapEngine()->close();
    }
}

QGCMapEngine *QGCMapEngine::instance()
{
    return _mapEngine();
}

void QGCMapEngine::init(const QString &databasePath)
{
    if (m_initialized || m_closed) {
        return;
    }

    m_initialized = true;

    m_worker = new QGCCacheWorker(this);
    m_worker->setDatabaseFile(databasePath);
    (void) connect(m_worker, &QGCCacheWorker::updateTotals, this, &QGCMapEngine::_updateTotals);
    (void) connect(m_worker, &QGCCacheWorker::retiredTileSetsDeleted, this, &QGCMapEngine::_retiredTileSetsDeleted);

    QGCMapTask *task = new QGCMapTask(QGCMapTask::TaskType::taskInit);
    if (!addTask(task)) {
        task->deleteLater();
        m_initialized = false;
    }
}

void QGCMapEngine::ensureInitialized()
{
    if (m_initialized || m_closed) {
        return;
    }

    QGeoFileTileCacheQGC::ensureInitialized();
    init(QGeoFileTileCacheQGC::getDatabaseFilePath());
}

bool QGCMapEngine::addTask(QGCMapTask *task)
{
    if (!m_worker) {
        return false;
    }

    // DirectConnection is intentional: the worker thread uses a custom loop (not
    // an event loop), so queued connections would never be delivered. The queue
    // is mutex-protected in enqueueTask, so calling from the main thread is safe.
    bool result = false;
    (void) QMetaObject::invokeMethod(m_worker, &QGCCacheWorker::enqueueTask, Qt::DirectConnection, qReturnArg(result), task);
    return result;
}

void QGCMapEngine::_updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize)
{
    emit updateTotals(totaltiles, totalsize, defaulttiles, defaultsize);

    const quint64 maxSize = static_cast<quint64>(QGeoFileTileCacheQGC::getMaxDiskCacheSetting()) * qPow(1024, 2);
    if (!m_pruning && (defaultsize > maxSize)) {
        m_pruning = true;

        const quint64 amountToPrune = defaultsize - maxSize;
        QGCPruneCacheTask *task = new QGCPruneCacheTask(amountToPrune);
        (void) connect(task, &QGCPruneCacheTask::pruned, this, &QGCMapEngine::_pruned);
        if (!addTask(task)) {
            task->deleteLater();
            m_pruning = false;
        }
    }
}

void QGCMapEngine::_retiredTileSetsDeleted(const QStringList& names)
{
    // The only provider that had offline tile sets and was removed is the earlier source of
    // terrain elevation
    qgcApp()->showAppMessage(
        tr("QGroundControl now takes terrain elevation from its own terrain tiles. These offline elevation "
           "tile sets hold data of the earlier source, which is no longer used, and were removed: %1.\n\n"
           "Create them again to have terrain elevation without an internet connection.")
            .arg(names.join(QStringLiteral(", "))),
        tr("Offline Elevation Removed"));
}
