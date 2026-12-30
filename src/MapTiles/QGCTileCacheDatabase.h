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

    explicit QGCTileCacheDatabase(const QString& databasePath);
    ~QGCTileCacheDatabase();

    /// Opens or creates the cache file. If the app stopped while an import was replacing it, the earlier cache is restored.
    bool init();
    bool connectDB();
    void disconnectDB();

    bool isValid() const { return _valid; }
    bool hasFailed() const { return _failed; }

    /// Names of the offline tile sets init() deleted because their provider was removed
    /// (UrlFactory::kRetiredCacheIds)
    QStringList retiredTileSetsDeleted() const { return _retiredTileSetsDeleted; }

    // Tiles
    /// Also takes the tile off the download list of the tile set, so that one that was not saved stays on it
    bool saveTile(const QString& hash, const QString& format, const QByteArray& img, const QString& type, quint64 tileSet);
    /// Returns the image, a missing marker for a confirmed gap in an offline set, or nullptr for a cache miss.
    std::unique_ptr<QGCCacheTile> getTile(const QString& hash);
    /// Records that a map used the tile, once a day at most: pruneCache() deletes the tiles unused for longest
    void markTileUsed(const QString& hash);
    std::optional<quint64> findTile(const QString& hash);

    // Tile Sets
    QList<TileSetRecord> getTileSets();
    /// \a sourceSuffix is that of the map (UrlFactory::sourceSuffix), which the cache worker's thread cannot ask for
    std::optional<quint64> createTileSet(const QString& name, const QString& mapTypeStr, double topleftLat, double topleftLon, double bottomRightLat, double bottomRightLon,
                                         int minZoom, int maxZoom, const QString& type, quint32 numTiles, const QString& sourceSuffix = QString());
    bool deleteTileSet(quint64 id);
    bool renameTileSet(quint64 setID, const QString& newName);
    std::optional<quint64> findTileSetID(const QString& name);
    /// Deletes the tiles that are in no offline tile set
    bool deleteCachedTiles();

    // Downloads
    /// An empty set may take its initial source from settings entered after the set was created.
    QList<QGCTile> getTileDownloadList(quint64 setID, int count, const QString& initialSource = {});
    bool updateTileDownloadState(quint64 setID, int state, const QString& hash);
    bool updateAllTileDownloadStates(quint64 setID, int state);
    /// Removes missing tiles from the download count and remembers where to show coarser imagery offline.
    bool dropMissingTiles(quint64 setID);
    /// Any one of the tiles that the set has saved
    std::optional<QGCTile> getSavedTile(quint64 setID);

    // Cache
    /// Deletes @a amount bytes of the tiles in no offline tile set, those unused for longest first
    bool pruneCache(quint64 amount);
    /// Shrinks the file by up to @a maxPages of the pages that deleted tiles left unused. A file from before this was
    /// possible is rebuilt at once instead, if more than half of it is unused.
    /// @return how many pages are left to release
    qint64 releaseFreePages(int maxPages);
    /// Records the data version of a provider whose tiles are replaced in place. If it differs
    /// from the version recorded for the cached tiles, every tile of the provider is deleted in
    /// the same transaction, along with the provider's offline tile sets, be they still empty.
    /// With no version recorded both are kept.
    /// @param deletedSets if set, receives the offline tile sets that were deleted
    /// @return true if tiles were deleted, false if the cache held none of another version,
    ///         nullopt if nothing was written
    std::optional<bool> updateDataVersion(const QString& type, const QString& version, QList<DeletedTileSet>* deletedSets = nullptr);
    void deleteBingNoTileTiles();
    /// Earlier versions gave the tiles of every source of a provider the same hashes, so which one a tile is of is not
    /// known. They become tiles of the source in \a sourceSuffixes (UrlFactory::sourceSuffixes).
    void adoptTilesWithoutSource(const QHash<int, QString>& sourceSuffixes);

    // Stats
    TotalsResult computeTotals();
    SetTotalsResult computeSetTotals(quint64 setID, bool isDefault, quint32 totalTileCount, const QString& type);

    // Import/Export
    /// The cache is replaced as a whole or, if anything fails, stays as it was
    DatabaseResult importSetsReplace(const QString& path, ProgressCallback progressCb);
    /// The tile sets of the file are added as a whole or, if anything fails, the cache stays as it was
    DatabaseResult importSetsMerge(const QString& path, ProgressCallback progressCb);
    /// Whether the file is an MBTiles file: the tiles of a map, as other programs save them
    static bool isMBTiles(const QString& path);
    /// Adds the images of an MBTiles file as tiles of the map ImportedMapProvider, in an offline tile set of their own.
    /// Where sets overlap, the most recently imported image is shown until its set is deleted.
    /// Unreadable images are skipped. If no usable tiles remain or the import fails, the cache stays as it was.
    /// @param replace deletes every other tile and offline tile set
    DatabaseResult importMBTiles(const QString& path, const QString& setName, bool replace, const ProgressCallback& progressCb);
    /// The credits that the imported MBTiles files ask for, each once, as the files have them: they can be HTML
    QStringList importedAttributions();
    /// If anything fails, no file is written, and one that is there already stays as it was
    DatabaseResult exportSets(const QList<TileSetRecord>& sets, const QString& path, ProgressCallback progressCb);

    // Exposed for unit tests only
    QSqlDatabase database() const;

    static constexpr const char* kBingNoTileDoneKey = "_deleteBingNoTileTilesDone";

private:
    bool _ensureConnected() const;
    bool _init(bool removeRetiredProviders);
    QSqlDatabase _database() const;
    bool _checkSchemaVersion();
    /// Whether the file is a tile cache of the current schema version
    static bool _canReplaceCache(const QString& path);
    /// Makes the copy of an imported file at \a path ready to take the place of this cache, which it leaves alone
    bool _prepareReplacement(const QString& path, DatabaseResult& result);
    /// Completes or undoes an importSetsReplace() that was interrupted. False if the earlier cache could not be restored.
    bool _recoverInterruptedReplacement();
    /// Whether the file of a closed database has all of its data: closing leaves the write-ahead log when that could
    /// not be written into the file, or when another program has it open
    static bool _isWrittenOut(const QString& path);
    /// Deletes a database along with its write-ahead log, which SQLite would apply to the next file of that name
    static void _removeDatabaseFiles(const QString& path);
    bool _createDB(QSqlDatabase db, bool createDefault = true);
    /// Nothing can use the cached tiles of a provider that was removed, and nothing else would
    /// ever delete those that are in no user tile set. Its offline tile sets go with them: they
    /// could never be completed, and would look as if they still held something.
    void _deleteRetiredProviders();
    quint64 _getDefaultTileSet();
    bool _deleteTilesByIDs(const QList<quint64>& ids);
    qint64 _pragmaValue(const QString& name) const;
    void _rebuildIfMostlyFree();
    void _checkpoint();
    /// The data version recorded in a tile cache for each provider, by cache id
    static QHash<int, QString> _recordedDataVersions(QSqlDatabase db);
    /// Retired providers and providers whose tiles may be out of date.
    static QSet<int> _typesNotToImport(QSqlDatabase importDB, const QHash<int, QString>& ownVersions);
    /// Filter the replacement cache and restore the data versions known before the import.
    bool _filterReplacement(const QHash<int, QString>& ownVersions, DatabaseResult& result);
    /// Deletes the cached tiles of a provider and the provider's offline tile sets: nothing
    /// downloads the tiles again, and a set left without them would look complete.
    /// The caller provides the transaction.
    /// @return how many tiles were deleted, nullopt if deleting failed
    std::optional<quint64> _deleteTilesAndTheirTileSets(int cacheId, QList<DeletedTileSet>* deletedSets = nullptr);
    /// Records in an exported file the data version of the tiles it holds, for providers that
    /// have one. An import leaves out such tiles when it cannot tell their version.
    /// @return false if a version could not be recorded
    bool _exportDataVersions(QSqlDatabase exportDB);
    DatabaseResult _writeExport(const QList<TileSetRecord>& sets, const QString& path, const ProgressCallback& progressCb);
    /// Gives a tile set that was copied to another cache the credit of the original. A cache of an earlier version has none.
    static void _copyAttribution(const QSqlDatabase& srcDB, quint64 srcSetID, const QSqlDatabase& dstDB, quint64 dstSetID);
    static bool _saveAttribution(const QSqlDatabase& db, quint64 setID, const QString& attribution);
    QString _deduplicateSetName(const QString& name);
    /// The caller provides the transaction.
    /// @return how many tiles were added to the set, nullopt if any could not be copied
    std::optional<quint64> _copyTilesForSet(QSqlDatabase srcDB, quint64 srcSetID, quint64 dstSetID, quint64& currentCount, quint64 tileCount, int& lastProgress,
                                            const ProgressCallback& progressCb, quint64& tilesIterated, const QSet<int>& skippedTypes);

    QString _databasePath;
    QString _connectionName;
    quint64 _defaultSet = kInvalidTileSet;
    bool _connected = false;
    bool _valid = false;
    bool _failed = false;
    QStringList _retiredTileSetsDeleted;
    static constexpr const char* kBackupSuffix = ".bak";     ///< of the cache while an imported file replaces it
    static constexpr const char* kImportSuffix = ".import";  ///< of the copy of the imported file
    static constexpr int kPruneBatchSize = 128;
    static constexpr qint64 kUseDateGranularitySecs = qint64{24} * 60 * 60;
    static constexpr int kIncrementalAutoVacuum = 2;  ///< value of PRAGMA auto_vacuum
    /// An upsert: a tile fetched again replaces the stored body, so an entry whose body a consumer
    /// rejected (treating it as a cache miss) does not outlive the fetch that corrects it. The
    /// tileID is kept, so the SetTiles rows of other sets holding the tile stand.
    static constexpr const char* kSaveTileSql =
        "INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(hash) DO UPDATE SET format = excluded.format, tile = excluded.tile, "
        "size = excluded.size, type = excluded.type, date = excluded.date";
    /// Leaves a tile that is there already as it is
    static constexpr const char* kAddTileSql = "INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?) ON CONFLICT(hash) DO NOTHING";
    static constexpr const char* kLinkTileSql = "INSERT OR IGNORE INTO SetTiles(tileID, setID) SELECT tileID, ? FROM Tiles WHERE hash = ?";
    static constexpr const char* kUniqueTilesSubquery =
        "SELECT A.tileID FROM SetTiles A JOIN SetTiles B ON A.tileID = B.tileID "
        "WHERE B.setID = ? GROUP BY A.tileID HAVING COUNT(A.tileID) = 1";
};
