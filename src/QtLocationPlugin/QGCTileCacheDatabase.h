#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

#include <memory>
#include <optional>

#include "QGCTileCacheTypes.h"
#include "QGCTile.h"

struct QGCCacheTile;
class QSqlDatabase;

class QGCTileCacheDatabase
{
public:
    static constexpr quint64 kInvalidTileSet = UINT64_MAX;
    static constexpr int kSchemaVersion = 1;

    explicit QGCTileCacheDatabase(const QString &databasePath);
    ~QGCTileCacheDatabase();

    bool init();
    bool connectDB();
    void disconnectDB();

    bool isValid() const { return _valid; }
    bool hasFailed() const { return _failed; }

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
    /// from the version the cached tiles belong to, or they have none, every tile of the provider
    /// is deleted in the same transaction, in every tile set.
    /// @return true if tiles were deleted, false if the cache held none of another version,
    ///         nullopt if nothing was written
    std::optional<bool> updateDataVersion(const QString& type, const QString& version);
    void deleteBingNoTileTiles();

    // Stats
    TotalsResult computeTotals();
    SetTotalsResult computeSetTotals(quint64 setID, bool isDefault, quint32 totalTileCount, const QString &type);

    // Import/Export
    DatabaseResult importSetsReplace(const QString &path, ProgressCallback progressCb);
    DatabaseResult importSetsMerge(const QString &path, ProgressCallback progressCb);
    DatabaseResult exportSets(const QList<TileSetRecord> &sets, const QString &path, ProgressCallback progressCb);

    // Exposed for unit tests only
    QSqlDatabase database() const;

    static constexpr const char *kBingNoTileDoneKey = "_deleteBingNoTileTilesDone";

private:
    bool _ensureConnected() const;
    QSqlDatabase _database() const;
    bool _checkSchemaVersion();
    bool _createDB(QSqlDatabase db, bool createDefault = true);
    quint64 _getDefaultTileSet();
    bool _deleteTilesByIDs(const QList<quint64> &ids);
    /// Drops the recorded data version of every provider with a tile added after @a tileID.
    /// Tiles merged in from another cache are of unknown version, and with the version gone
    /// updateDataVersion deletes that provider's tiles.
    bool _forgetDataVersionsOfTilesAfter(quint64 tileID);
    QString _deduplicateSetName(const QString &name);
    quint64 _copyTilesForSet(QSqlDatabase srcDB, quint64 srcSetID, quint64 dstSetID,
                              quint64 &currentCount, quint64 tileCount,
                              int &lastProgress, ProgressCallback progressCb,
                              quint64 *tilesIteratedOut, bool useTransaction = true);

    QString _databasePath;
    QString _connectionName;
    quint64 _defaultSet = kInvalidTileSet;
    bool _connected = false;
    bool _valid = false;
    bool _failed = false;
    static constexpr int kPruneBatchSize = 128;
    static constexpr const char *kUniqueTilesSubquery =
        "SELECT A.tileID FROM SetTiles A JOIN SetTiles B ON A.tileID = B.tileID "
        "WHERE B.setID = ? GROUP BY A.tileID HAVING COUNT(A.tileID) = 1";
};
