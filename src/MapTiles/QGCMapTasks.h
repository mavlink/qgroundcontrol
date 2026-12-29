#pragma once

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QQueue>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "QGCMapTaskBase.h"
#include "QGCTile.h"
#include "QGCTileCacheTypes.h"

struct QGCCacheTile;
class QGCCachedTileSet;

//-----------------------------------------------------------------------------

class QGCFetchTileSetTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCFetchTileSetTask(QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskFetchTileSets, parent)
    {}
    ~QGCFetchTileSetTask() = default;

    void setTileSetFetched(QGCCachedTileSet* tileSet) { emit tileSetFetched(tileSet); }

signals:
    void tileSetFetched(QGCCachedTileSet* tileSet);
};

//-----------------------------------------------------------------------------

class QGCCreateTileSetTask : public QGCMapTask
{
    Q_OBJECT

public:
    /// To be created on the main thread, where the settings can be read that name the source of the set's tiles
    explicit QGCCreateTileSetTask(QGCCachedTileSet* tileSet, QObject* parent = nullptr);
    ~QGCCreateTileSetTask();

    QGCCachedTileSet* tileSet() { return m_tileSet; }
    /// see UrlFactory::sourceSuffix
    QString sourceSuffix() const { return m_sourceSuffix; }

    void setTileSetSaved()
    {
        m_saved = true;
        emit tileSetSaved(m_tileSet);
    }

signals:
    void tileSetSaved(QGCCachedTileSet* tileSet);

private:
    QGCCachedTileSet* const m_tileSet = nullptr;
    const QString m_sourceSuffix;
    bool m_saved = false;
};

//-----------------------------------------------------------------------------

class QGCFetchTileTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCFetchTileTask(const QString& hash, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskFetchTile, parent)
        , m_hash(hash)
    {}
    ~QGCFetchTileTask() = default;

    void setTileFetched(QGCCacheTile* tile) { emit tileFetched(tile); }

    QString hash() const { return m_hash; }

signals:
    void tileFetched(QGCCacheTile* tile);

private:
    const QString m_hash;
};

//-----------------------------------------------------------------------------

class QGCSaveTileTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCSaveTileTask(QGCCacheTile* tile, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskCacheTile, parent)
        , m_tile(tile)
    {}
    ~QGCSaveTileTask();

    const QGCCacheTile* tile() const { return m_tile; }
    QGCCacheTile* tile() { return m_tile; }

    void setTileSaved() { emit tileSaved(); }

signals:
    void tileSaved();

private:
    QGCCacheTile* const m_tile = nullptr;
};

//-----------------------------------------------------------------------------

class QGCGetTileDownloadListTask : public QGCMapTask
{
    Q_OBJECT

public:
    QGCGetTileDownloadListTask(quint64 setID, int count, const QString& initialSource = {}, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskGetTileDownloadList, parent)
        , m_setID(setID)
        , m_count(count)
        , m_initialSource(initialSource)
    {}
    ~QGCGetTileDownloadListTask() = default;

    quint64 setID() const { return m_setID; }
    int count() const { return m_count; }
    const QString& initialSource() const { return m_initialSource; }

    void setTileListFetched(const QQueue<QGCTile*>& tiles) { emit tileListFetched(tiles); }

signals:
    void tileListFetched(QQueue<QGCTile*> tiles);

private:
    const quint64 m_setID = 0;
    const int m_count = 0;
    const QString m_initialSource;
};

//-----------------------------------------------------------------------------

class QGCUpdateTileDownloadStateTask : public QGCMapTask
{
    Q_OBJECT

public:
    QGCUpdateTileDownloadStateTask(quint64 setID, QGCTile::TileState state, const QString& hash, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskUpdateTileDownloadState, parent)
        , m_setID(setID)
        , m_state(state)
        , m_hash(hash)
    {}
    ~QGCUpdateTileDownloadStateTask() = default;

    QString hash() const { return m_hash; }
    quint64 setID() const { return m_setID; }
    QGCTile::TileState state() const { return m_state; }

private:
    const quint64 m_setID = 0;
    const QGCTile::TileState m_state = QGCTile::StatePending;
    const QString m_hash;
};

//-----------------------------------------------------------------------------

/// see QGCTileCacheDatabase::getSavedTile
class QGCGetSavedTileTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCGetSavedTileTask(quint64 setID, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskGetSavedTile, parent)
        , m_setID(setID)
    {}
    ~QGCGetSavedTileTask() = default;

    quint64 setID() const { return m_setID; }

    void setSavedTileFetched(const QGCTile& tile) { emit savedTileFetched(tile); }

signals:
    void savedTileFetched(const QGCTile& tile);

private:
    const quint64 m_setID = 0;
};

//-----------------------------------------------------------------------------

/// see QGCTileCacheDatabase::dropMissingTiles
class QGCDropMissingTilesTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCDropMissingTilesTask(quint64 setID, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskDropMissingTiles, parent)
        , m_setID(setID)
    {}
    ~QGCDropMissingTilesTask() = default;

    quint64 setID() const { return m_setID; }

private:
    const quint64 m_setID = 0;
};

//-----------------------------------------------------------------------------

class QGCDeleteTileSetTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCDeleteTileSetTask(quint64 setID, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskDeleteTileSet, parent)
        , m_setID(setID)
    {}
    ~QGCDeleteTileSetTask() = default;

    quint64 setID() const { return m_setID; }

    void setTileSetDeleted() { emit tileSetDeleted(m_setID); }

signals:
    void tileSetDeleted(quint64 setID);

private:
    const quint64 m_setID = 0;
};

//-----------------------------------------------------------------------------

class QGCRenameTileSetTask : public QGCMapTask
{
    Q_OBJECT

public:
    QGCRenameTileSetTask(quint64 setID, const QString& newName, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskRenameTileSet, parent)
        , m_setID(setID)
        , m_newName(newName)
    {}
    ~QGCRenameTileSetTask() = default;

    quint64 setID() const { return m_setID; }
    QString newName() const { return m_newName; }

private:
    const quint64 m_setID = 0;
    const QString m_newName;
};

//-----------------------------------------------------------------------------

class QGCPruneCacheTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCPruneCacheTask(quint64 amount, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskPruneCache, parent)
        , m_amount(amount)
    {}
    ~QGCPruneCacheTask() = default;

    quint64 amount() const { return m_amount; }

    void setPruned() { emit pruned(); }

signals:
    void pruned();

private:
    const quint64 m_amount = 0;
};

//-----------------------------------------------------------------------------

/// Records a provider's data version. If its cached tiles belong to another one, deletes them and
/// the provider's offline tile sets.
class QGCUpdateDataVersionTask : public QGCMapTask
{
    Q_OBJECT

public:
    QGCUpdateDataVersionTask(const QString& type, const QString& version, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskUpdateDataVersion, parent)
        , m_type(type)
        , m_version(version)
    {}

    ~QGCUpdateDataVersionTask() = default;

    QString mapType() const { return m_type; }

    QString version() const { return m_version; }

    void setVersionUpdated(bool tilesDeleted, const QList<quint64>& deletedSetIDs, const QStringList& deletedSetNames)
    {
        emit versionUpdated(tilesDeleted, deletedSetIDs, deletedSetNames);
    }

signals:
    /// @param tilesDeleted true if the cache held tiles of another version, now deleted
    /// @param deletedSetIDs the offline tile sets of the provider, deleted too
    /// @param deletedSetNames their names, in the same order
    void versionUpdated(bool tilesDeleted, const QList<quint64>& deletedSetIDs, const QStringList& deletedSetNames);

private:
    const QString m_type;
    const QString m_version;
};

//-----------------------------------------------------------------------------

/// Deletes the tiles that are in no offline tile set
class QGCClearCacheTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCClearCacheTask(QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskClearCache, parent)
    {}
    ~QGCClearCacheTask() = default;

    void setCacheCleared() { emit cacheCleared(); }

signals:
    void cacheCleared();
};

//-----------------------------------------------------------------------------

class QGCExportTileTask : public QGCMapTask
{
    Q_OBJECT

public:
    explicit QGCExportTileTask(const QList<TileSetRecord>& sets, const QString& path, QObject* parent = nullptr)
        : QGCMapTask(TaskType::taskExport, parent)
        , m_sets(sets)
        , m_path(path)
    {}
    ~QGCExportTileTask() = default;

    const QList<TileSetRecord>& sets() const { return m_sets; }
    QString path() const { return m_path; }

    void setExportCompleted() { emit actionCompleted(); }

    void setProgress(int percentage) { emit actionProgress(percentage); }

signals:
    void actionCompleted();
    void actionProgress(int percentage);

private:
    const QList<TileSetRecord> m_sets;
    const QString m_path;
};

//-----------------------------------------------------------------------------

class QGCImportTileTask : public QGCMapTask
{
    Q_OBJECT

public:
    /// To be created on the main thread, where the settings can be read that name the sources of tiles
    QGCImportTileTask(const QString& path, bool replace, QObject* parent = nullptr);
    ~QGCImportTileTask() = default;

    QString path() const { return m_path; }
    bool replace() const { return m_replace; }
    /// see UrlFactory::sourceSuffixes
    QHash<int, QString> sourceSuffixes() const { return m_sourceSuffixes; }
    int progress() const { return m_progress; }

    void setImportCompleted(const QSet<int>& importedTypes) { emit actionCompleted(m_replace, importedTypes); }

    void setTilesLeftOut(quint64 count, const QStringList& setNames) { emit tilesLeftOut(count, setNames); }

    void setProgress(int percentage)
    {
        m_progress = percentage;
        emit actionProgress(percentage);
    }

signals:
    void actionCompleted(bool replaced, const QSet<int>& importedTypes);
    void actionProgress(int percentage);
    /// Includes incompatible tile sets even if they held no tiles yet.
    void tilesLeftOut(quint64 count, const QStringList& setNames);

private:
    const QString m_path;
    const bool m_replace = false;
    const QHash<int, QString> m_sourceSuffixes;
    int m_progress = 0;
};

//-----------------------------------------------------------------------------
