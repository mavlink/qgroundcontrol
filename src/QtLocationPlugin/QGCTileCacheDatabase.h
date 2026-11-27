#pragma once

#include <memory>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "QGCTile.h"
#include "QGCTileCacheTypes.h"

struct QGCCacheTile;
class QSqlDatabase;

class QGCTileCacheDatabase
{
public:
    static constexpr quint64 kInvalidTileSet = UINT64_MAX;
    static constexpr int kSchemaVersion = 1;
    /// Start of the name of a directory beside the database that an archive is unpacked into for its import
    static constexpr QLatin1StringView kUnpackDirectoryPrefix{"qgc_tiles_"};

    explicit QGCTileCacheDatabase(const QString &databasePath);
    ~QGCTileCacheDatabase();

    bool init();
    bool connectDB();
    void disconnectDB();

    bool isValid() const { return _valid; }
    bool hasFailed() const { return _failed; }

    /// Names of the offline tile sets init() deleted because their provider was removed
    /// (UrlFactory::kRetiredCacheIds)
    QStringList retiredTileSetsDeleted() const { return _retiredTileSetsDeleted; }

    // Tiles
    bool saveTile(const QString &hash, const QString &format, const QByteArray &img, const QString &type, quint64 tileSet);
    std::unique_ptr<QGCCacheTile> getTile(const QString &hash);
    std::optional<quint64> findTile(const QString &hash);

    // Tile Sets
    QList<TileSetRecord> getTileSets();
    std::optional<quint64> createTileSet(const QString &name, const QString &mapTypeStr,
                                         double topleftLat, double topleftLon,
                                         double bottomRightLat, double bottomRightLon,
                                         int minZoom, int maxZoom, const QString &type, quint32 numTiles);
    bool deleteTileSet(quint64 id);
    bool renameTileSet(quint64 setID, const QString &newName);
    std::optional<quint64> findTileSetID(const QString &name);
    bool resetDatabase();

    // Downloads
    QList<QGCTile> getTileDownloadList(quint64 setID, int count);
    bool updateTileDownloadState(quint64 setID, int state, const QString &hash);
    bool updateAllTileDownloadStates(quint64 setID, int state);

    // Cache
    bool pruneCache(quint64 amount);
    /// Records the data version of a provider whose tiles are replaced in place. If it differs
    /// from the version recorded for the cached tiles, every tile of the provider is deleted in
    /// the same transaction, along with the provider's offline tile sets, be they still empty.
    /// With no version recorded both are kept.
    /// @param deletedSets if set, receives the offline tile sets that were deleted
    /// @return true if tiles were deleted, false if the cache held none of another version,
    ///         nullopt if nothing was written
    std::optional<bool> updateDataVersion(const QString& type, const QString& version,
                                          QList<DeletedTileSet>* deletedSets = nullptr);
    void deleteBingNoTileTiles();

    // Stats
    TotalsResult computeTotals();
    SetTotalsResult computeSetTotals(quint64 setID, bool isDefault, quint32 totalTileCount, const QString &type);

    // Import/Export
    /// Replace the cache with a tile set file. A file that is not one, or is of another schema version, is refused,
    /// and so is the import that fails at any step: the cache is then as it was. While the cache is replaced, it is
    /// kept in a backup beside it. A backup that an import left, by a crash or a failed restore, is never removed:
    /// while there is one, the import is refused. init() puts it back if no cache is in its place
    /// @param movable Whether @a path may be moved into place: a file of the caller's own, on the disk of the database.
    ///        It is copied if it cannot be moved
    DatabaseResult importSetsReplace(const QString& path, ProgressCallback progressCb, bool movable = false);
    /// Add the tile sets of a tile set file to the cache. A file that is not one is refused
    DatabaseResult importSetsMerge(const QString &path, ProgressCallback progressCb);
    DatabaseResult exportSets(const QList<TileSetRecord> &sets, const QString &path, ProgressCallback progressCb);

    /// SQLite URI that opens @a absolutePath read-only, as it is ("immutable"). Its authority stays empty, as SQLite
    /// requires: a UNC path (//server/share/x.db) gives file:////server/share/x.db, a drive path file:///C:/x.db
    static QString immutableFileUri(const QString& absolutePath);

    // Exposed for unit tests only
    QSqlDatabase database() const;

    static constexpr const char *kBingNoTileDoneKey = "_deleteBingNoTileTilesDone";

private:
    bool _ensureConnected() const;
    QSqlDatabase _database() const;
    bool _checkSchemaVersion();
    /// Why a file cannot be imported, empty if it can
    /// @param requireCurrentSchema Whether the file must have the schema version of the cache, which a replace import
    ///        needs: init() would discard the tiles of another
    static QString _importRefusal(const QString& path, bool requireCurrentSchema);
    /// Put the cache that importSetsReplace() set aside back in place, and open it
    /// @param ownDataVersions The data versions that cache records, for a cache made anew where it cannot be put back
    /// @return What became of it, for the message of the failed import
    QString _restoreAfterFailedImport(const QString& backupPath, bool hasBackup,
                                      const QHash<int, QString>& ownDataVersions);
    bool _createDB(QSqlDatabase db, bool createDefault = true);
    /// Nothing can use the cached tiles of a provider that was removed, and nothing else would
    /// ever delete those that are in no user tile set. Its offline tile sets go with them: they
    /// could never be completed, and would look as if they still held something.
    void _deleteRetiredProviders();
    quint64 _getDefaultTileSet();
    bool _deleteTilesByIDs(const QList<quint64> &ids);
    /// The data version recorded in a tile cache for each provider, by cache id
    static QHash<int, QString> _recordedDataVersions(QSqlDatabase db);
    /// Providers whose tiles a merge must leave out: their tiles are replaced in place on the
    /// server, and the import does not record the same data version for them as this cache does.
    /// A tile of an unknown or another version could carry an error that has since been fixed.
    QSet<int> _typesNotToMerge(QSqlDatabase importDB);
    /// After another cache replaced this one: deletes the incoming tiles of versioned providers,
    /// and those providers' tile sets, unless it records the data version for them that this
    /// cache had recorded, @a ownVersions. What this cache had recorded stays as it was.
    /// @param setsLeftOut if set, receives the names of the deleted tile sets
    /// @return how many tiles were deleted, nullopt if deleting failed
    std::optional<quint64> _deleteImportedTilesOfOtherDataVersions(const QHash<int, QString>& ownVersions,
                                                                   QStringList* setsLeftOut = nullptr);
    /// Records @a versions, by cache id, in place of the data versions the cache records.
    /// @return false if the cache may record other versions than those
    [[nodiscard]] bool _restoreDataVersions(const QHash<int, QString>& versions);
    /// Deletes the cached tiles of a provider and the provider's offline tile sets: nothing
    /// downloads the tiles again, and a set left without them would look complete.
    /// The caller provides the transaction.
    /// @return how many tiles were deleted, nullopt if deleting failed
    std::optional<quint64> _deleteTilesAndTheirTileSets(int cacheId, QList<DeletedTileSet>* deletedSets = nullptr);
    /// Records in an exported file the data version of the tiles it holds, for providers that
    /// have one. An import leaves out such tiles when it cannot tell their version.
    void _exportDataVersions(QSqlDatabase exportDB);
    QString _deduplicateSetName(const QString &name);
    quint64 _copyTilesForSet(QSqlDatabase srcDB, quint64 srcSetID, quint64 dstSetID, quint64& currentCount,
                             quint64 tileCount, int& lastProgress, ProgressCallback progressCb,
                             quint64* tilesIteratedOut, const QSet<int>& skippedTypes, bool useTransaction = true);

    QString _databasePath;
    QString _connectionName;
    quint64 _defaultSet = kInvalidTileSet;
    bool _connected = false;
    bool _valid = false;
    bool _failed = false;
    QStringList _retiredTileSetsDeleted;
    static constexpr int kPruneBatchSize = 128;
    static constexpr const char *kUniqueTilesSubquery =
        "SELECT A.tileID FROM SetTiles A JOIN SetTiles B ON A.tileID = B.tileID "
        "WHERE B.setID = ? GROUP BY A.tileID HAVING COUNT(A.tileID) = 1";
};
