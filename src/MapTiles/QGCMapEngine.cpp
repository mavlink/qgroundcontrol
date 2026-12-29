#include "QGCMapEngine.h"

#include <mutex>

#include <QtCore/QApplicationStatic>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QStandardPaths>

#include "AppMessages.h"
#include "AppSettings.h"
#include "Fact.h"
#include "MapProvider.h"
#include "MapsSettings.h"
#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTile.h"
#include "QGCTileCacheWorker.h"
#include "QGCTileSet.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(QGCMapEngineLog, "MapTiles.QGCMapEngine")

Q_APPLICATION_STATIC(QGCMapEngine, qgcMapEngineInstance);

QString QGCMapEngine::_databaseFilePath;
std::atomic<bool> QGCMapEngine::_cacheWasReset = false;

QGCMapEngine* getQGCMapEngine()
{
    return QGCMapEngine::instance();
}

QGCMapEngine::QGCMapEngine(QObject* parent)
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
    if (qgcMapEngineInstance.exists()) {
        qgcMapEngineInstance()->close();
    }
}

QGCMapEngine* QGCMapEngine::instance()
{
    return qgcMapEngineInstance();
}

void QGCMapEngine::init(const QString& databasePath)
{
    if (m_initialized || m_closed) {
        return;
    }

    m_initialized = true;

    m_worker = new QGCCacheWorker(this);
    m_worker->setDatabaseFile(databasePath);
    m_worker->setSourceSuffixes(UrlFactory::sourceSuffixes());
    (void) connect(m_worker, &QGCCacheWorker::updateTotals, this, &QGCMapEngine::_updateTotals);
    (void) connect(m_worker, &QGCCacheWorker::retiredTileSetsDeleted, this, &QGCMapEngine::_retiredTileSetsDeleted);
    (void) connect(m_worker, &QGCCacheWorker::importedAttributionsRead, this, &QGCMapEngine::_importedAttributionsRead);
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        QList<Fact*> settings = provider->sourceSettings();
        if (Fact* const token = provider->tokenSetting()) {
            settings.append(token);  // tiles refused without it are not asked for again
        }
        for (const Fact* const setting : std::as_const(settings)) {
            // The worker is the context, as shutdown() deletes it
            (void) connect(setting, &Fact::rawValueChanged, m_worker, [this, mapType = provider->getMapName()] { emit tilesChanged(mapType); });
        }
    }

    QGCMapTask* task = new QGCMapTask(QGCMapTask::TaskType::taskInit);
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

    static std::once_flag cachePathInit;
    std::call_once(cachePathInit, [] { _initCachePath(); });
    init(_databaseFilePath);
}

void QGCMapEngine::cacheTile(const QString& type, int x, int y, int z, const QByteArray& image, const QString& format, qulonglong set)
{
    cacheTile(type, UrlFactory::getTileHash(type, x, y, z), image, format, set);
}

void QGCMapEngine::cacheTile(const QString& type, const QString& hash, const QByteArray& image, const QString& format, qulonglong set)
{
    // The tile of an unknown provider has no hash
    if (hash.isEmpty() || SettingsManager::instance()->appSettings()->disableAllPersistence()->rawValue().toBool()) {
        return;
    }

    QGCSaveTileTask* task = new QGCSaveTileTask(new QGCCacheTile(hash, image, format, type, set));
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
    }
}

QGCFetchTileTask* QGCMapEngine::createFetchTileTask(const QString& type, int x, int y, int z)
{
    return new QGCFetchTileTask(UrlFactory::getTileHash(type, x, y, z));
}

bool QGCMapEngine::_wipeDirectory(const QString& dirPath)
{
    bool result = true;

    const QDir dir(dirPath);
    if (dir.exists(dirPath)) {
        _cacheWasReset = true;

        const QFileInfoList fileList = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::System | QDir::Hidden | QDir::AllDirs | QDir::Files, QDir::DirsFirst);
        for (const QFileInfo& info : fileList) {
            if (info.isDir()) {
                result = _wipeDirectory(info.absoluteFilePath());
            } else {
                result = QFile::remove(info.absoluteFilePath());
            }

            if (!result) {
                return result;
            }
        }
        result = dir.rmdir(dirPath);
    }

    return result;
}

void QGCMapEngine::_wipeOldCaches()
{
    const QStringList oldCaches = {"/QGCMapCache55", "/QGCMapCache100", "/QGCMapCache300"};
    for (const QString& cache : oldCaches) {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
        QString oldCacheDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
        QString oldCacheDir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
#endif
        oldCacheDir += cache;
        _wipeDirectory(oldCacheDir);
    }
}

void QGCMapEngine::_initCachePath()
{
    _wipeOldCaches();

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
#endif
    cacheDir += QStringLiteral("/QGCMapCache");
    if (!QGCFileHelper::ensureDirectoryExists(cacheDir)) {
        qCWarning(QGCMapEngineLog) << "Could not create mapping disk cache directory:" << cacheDir;

        cacheDir = QDir::homePath() + QStringLiteral("/.qgcmapscache/");
        if (!QGCFileHelper::ensureDirectoryExists(cacheDir)) {
            qCWarning(QGCMapEngineLog) << "Could not create mapping disk cache directory:" << cacheDir;
            cacheDir.clear();
        }
    }

    if (!cacheDir.isEmpty()) {
        _databaseFilePath = cacheDir + QStringLiteral("/qgcMapCache.db");
        qCDebug(QGCMapEngineLog) << "Map Cache in:" << _databaseFilePath;
    } else {
        qCCritical(QGCMapEngineLog) << "Could not find suitable map cache directory.";
    }

    if (_cacheWasReset) {
        QGC::showAppMessage(
            tr("The Offline Map Cache database has been upgraded. "
               "Your old map cache sets have been reset."));
    }
}

bool QGCMapEngine::addTask(QGCMapTask* task)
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

    const quint64 maxSizeMB = SettingsManager::instance()->mapsSettings()->maxCacheDiskSize()->rawValue().toUInt();
    const quint64 maxSize = maxSizeMB * 1024 * 1024;
    if (!m_pruning && (defaultsize > maxSize)) {
        m_pruning = true;

        const quint64 amountToPrune = defaultsize - maxSize;
        QGCPruneCacheTask* task = new QGCPruneCacheTask(amountToPrune);
        (void) connect(task, &QGCPruneCacheTask::pruned, this, &QGCMapEngine::_pruned);
        // A prune that failed must not keep later ones from starting
        (void) connect(task, &QGCMapTask::error, this, &QGCMapEngine::_pruned);
        if (!addTask(task)) {
            task->deleteLater();
            m_pruning = false;
        }
    }
}

void QGCMapEngine::_importedAttributionsRead(const QStringList& attributions)
{
    if (attributions != m_importedAttributions) {
        m_importedAttributions = attributions;
        emit importedAttributionsChanged();
    }
}

void QGCMapEngine::_retiredTileSetsDeleted(const QStringList& names)
{
    QGC::showAppMessage(tr("These offline tile sets hold tiles that QGroundControl no longer uses, and were removed: %1.\n\n"
                           "To have a map or terrain elevation of their areas without an internet connection, create new ones.")
                            .arg(names.join(QStringLiteral(", "))),
                        tr("Offline Tile Sets Removed"));
}
