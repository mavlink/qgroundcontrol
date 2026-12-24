#pragma once

#include <atomic>

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

class QGCFetchTileTask;
class QGCMapTask;
class QGCCacheWorker;

class QGCMapEngine : public QObject
{
    Q_OBJECT

public:
    explicit QGCMapEngine(QObject* parent = nullptr);
    ~QGCMapEngine();

    void init(const QString& databasePath);

    /// Initializes the engine with the application's tile cache database unless that already happened. Whatever
    /// uses the tile cache calls this first.
    void ensureInitialized();
    bool addTask(QGCMapTask* task);

    /// Stops the cache worker thread and closes the database. Call before
    /// QCoreApplication teardown when the engine was initialized outside the
    /// normal QML map lifecycle (e.g. unit test runs).
    void shutdown();

    /// Final shutdown: shutdown(), then ignore later init() calls, so a map created during teardown
    /// cannot reopen the database once the application object is gone.
    void close();

    /// close() on the application's engine, if one was created.
    static void closeInstance();

    static QGCMapEngine* instance();

    /// Saves a tile to the application's tile cache, in tile set \a set when given. Nothing is saved while
    /// persistence is disabled, or for an unknown provider type.
    static void cacheTile(const QString& type, int x, int y, int z, const QByteArray& image, const QString& format, qulonglong set = UINT64_MAX);
    static void cacheTile(const QString& type, const QString& hash, const QByteArray& image, const QString& format, qulonglong set = UINT64_MAX);

    /// A task which fetches a tile from the cache. The caller connects to it and adds it with addTask. For an
    /// unknown provider type the task finds no tile.
    static QGCFetchTileTask* createFetchTileTask(const QString& type, int x, int y, int z);

    /// See QGCTileCacheDatabase::importedAttributions. None until the tile cache was opened
    const QStringList& importedAttributions() const { return m_importedAttributions; }

signals:
    void importedAttributionsChanged();
    void updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize);
    /// The map \a mapType may have other tiles than before: an import finished, or its source was changed in the settings
    void tilesChanged(const QString& mapType);

private slots:
    void _updateTotals(quint32 totaltiles, quint64 totalsize, quint32 defaulttiles, quint64 defaultsize);
    void _pruned() { m_pruning = false; }

    void _retiredTileSetsDeleted(const QStringList& names);
    void _importedAttributionsRead(const QStringList& attributions);

private:
    static void _initCachePath();
    static bool _wipeDirectory(const QString& dirPath);
    static void _wipeOldCaches();

    static QString _databaseFilePath;
    static std::atomic<bool> _cacheWasReset;

    QGCCacheWorker* m_worker = nullptr;
    QStringList m_importedAttributions;
    bool m_pruning = false;
    std::atomic<bool> m_initialized = false;
    std::atomic<bool> m_closed = false;
};

extern QGCMapEngine* getQGCMapEngine();
