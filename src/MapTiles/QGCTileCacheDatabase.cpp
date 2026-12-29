#include "QGCTileCacheDatabase.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QUuid>
#include <QtGui/QImage>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "GenericMapProvider.h"
#include "MapProvider.h"
#include "QGCCacheTile.h"
#include "QGCLoggingCategory.h"
#include "QGCMapUrlEngine.h"
#include "QGCSqlHelper.h"
#include "QGCTile.h"
#include "QGCTileSet.h"

QGC_LOGGING_CATEGORY(QGCTileCacheDatabaseLog, "MapTiles.QGCTileCacheDatabase")

static std::atomic<quint64> s_connectionCounter{0};

namespace {

int importedMapCacheId()
{
    static const int id = UrlFactory::cacheIdFromProviderType(QString::fromLatin1(ImportedMapProvider::kProviderKey));
    return id;
}

// Each file owns its images. A fixed-width suffix lets the hash index select the newest
// set at a coordinate, falling back to older sets and finally to legacy, unsuffixed tiles.
QString importedMapSuffix(quint64 setID)
{
    return QStringLiteral("-%1").arg(setID, 20, 10, QLatin1Char('0'));
}

bool selectTile(QSqlQuery& query, const QString& hash)
{
    if ((hash.size() == UrlFactory::kHashLengthWithoutSource) && (QStringView(hash).left(UrlFactory::kHashCacheIdDigits).toInt() == importedMapCacheId())) {
        if (!query.prepare(QStringLiteral("SELECT tile, format, type, tileID FROM Tiles WHERE hash BETWEEN ? AND ? ORDER BY hash DESC LIMIT 1"))) {
            return false;
        }
        query.addBindValue(hash);
        query.addBindValue(hash + importedMapSuffix(UINT64_MAX));
    } else {
        if (!query.prepare(QStringLiteral("SELECT tile, format, type, tileID FROM Tiles WHERE hash = ?"))) {
            return false;
        }
        query.addBindValue(hash);
    }
    return query.exec() && query.next();
}

bool copyMissingTiles(const QSqlDatabase& srcDB, quint64 srcSetID, const QSqlDatabase& dstDB, quint64 dstSetID)
{
    QSqlQuery source(srcDB);
    source.setForwardOnly(true);
    if (!source.prepare(QStringLiteral("SELECT hash FROM MissingTiles WHERE setID = ?"))) {
        return !srcDB.tables().contains(QStringLiteral("MissingTiles"));  // older export
    }
    source.addBindValue(srcSetID);
    QSqlQuery insert(dstDB);
    if (!source.exec() || !insert.prepare(QStringLiteral("INSERT INTO MissingTiles(setID, hash) VALUES(?, ?)"))) {
        return false;
    }
    insert.bindValue(0, dstSetID);
    while (source.next()) {
        insert.bindValue(1, source.value(0));
        if (!insert.exec()) {
            return false;
        }
    }
    return !source.lastError().isValid();
}

struct TileArea
{
    double west = 0.;
    double south = 0.;
    double east = 0.;
    double north = 0.;
};

/// The area that an MBTiles file names as "west,south,east,north" in degrees, or none if that is no area
std::optional<TileArea> mbtilesBounds(const QString& bounds)
{
    const QStringList edges = bounds.split(QLatin1Char(','));
    std::array<double, 4> degrees;
    if (edges.size() != static_cast<qsizetype>(degrees.size())) {
        return std::nullopt;
    }
    for (size_t i = 0; i < degrees.size(); i++) {
        bool isNumber = false;
        degrees[i] = edges[static_cast<qsizetype>(i)].trimmed().toDouble(&isNumber);
        if (!isNumber || !std::isfinite(degrees[i])) {
            return std::nullopt;
        }
    }
    const TileArea area{.west = degrees[0], .south = degrees[1], .east = degrees[2], .north = degrees[3]};
    if ((area.west < -180.) || (area.east > 180.) || (area.west >= area.east) || (area.south < -90.) || (area.north > 90.) || (area.south >= area.north)) {
        return std::nullopt;
    }
    return area;
}

}  // namespace

QGCTileCacheDatabase::QGCTileCacheDatabase(const QString& databasePath)
    : _databasePath(databasePath)
    , _connectionName(QStringLiteral("QGCTileCache_%1").arg(s_connectionCounter.fetch_add(1)))
{}

QGCTileCacheDatabase::~QGCTileCacheDatabase()
{
    disconnectDB();
}

QSqlDatabase QGCTileCacheDatabase::_database() const
{
    return QSqlDatabase::database(_connectionName);
}

QSqlDatabase QGCTileCacheDatabase::database() const
{
    return _database();
}

bool QGCTileCacheDatabase::_ensureConnected() const
{
    if (!_connected || !_valid) {
        qCWarning(QGCTileCacheDatabaseLog) << "Database not connected";
        return false;
    }
    return true;
}

bool QGCTileCacheDatabase::_checkSchemaVersion()
{
    QSqlDatabase db = _database();
    const auto current = QGCSqlHelper::userVersion(db);
    if (!current) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to read schema version";
        return false;
    }

    const int version = *current;
    if (version == kSchemaVersion) {
        return true;
    }

    QSqlQuery query(db);

    if (version == 0) {
        // Either a fresh database or a legacy database created before versioning.
        // Check for existing data — if Tiles table exists with rows, it's legacy.
        // Legacy DBs stored map type as text; migration is not supported so the cache is rebuilt.
        if (query.exec("SELECT COUNT(*) FROM Tiles") && query.next() && query.value(0).toInt() > 0) {
            qCWarning(QGCTileCacheDatabaseLog) << "Legacy database detected (no schema version). Discarding cached tiles and rebuilding.";
            _defaultSet = kInvalidTileSet;
            query.exec("DROP TABLE IF EXISTS TilesDownload");
            query.exec("DROP TABLE IF EXISTS MissingTiles");
            query.exec("DROP TABLE IF EXISTS SetTiles");
            query.exec("DROP TABLE IF EXISTS TileSetAttributions");
            query.exec("DROP TABLE IF EXISTS Tiles");
            query.exec("DROP TABLE IF EXISTS TileSets");
            query.exec("DROP TABLE IF EXISTS DataVersions");
        }
        return true;
    }

    // Future: handle incremental migrations here (version < kSchemaVersion).
    qCWarning(QGCTileCacheDatabaseLog) << "Unknown schema version" << version << "(expected" << kSchemaVersion << "). Resetting cache.";
    _defaultSet = kInvalidTileSet;
    query.exec("DROP TABLE IF EXISTS TilesDownload");
    query.exec("DROP TABLE IF EXISTS MissingTiles");
    query.exec("DROP TABLE IF EXISTS SetTiles");
    query.exec("DROP TABLE IF EXISTS TileSetAttributions");
    query.exec("DROP TABLE IF EXISTS Tiles");
    query.exec("DROP TABLE IF EXISTS TileSets");
    query.exec("DROP TABLE IF EXISTS DataVersions");
    return true;
}

bool QGCTileCacheDatabase::_init(bool removeRetiredProviders)
{
    _failed = false;
    if (!_databasePath.isEmpty()) {
        qCDebug(QGCTileCacheDatabaseLog) << "Mapping cache directory:" << _databasePath;
        if (connectDB()) {
            if (!_checkSchemaVersion()) {
                _failed = true;
                disconnectDB();
                return false;
            }
            _valid = _createDB(_database());
            if (!_valid) {
                _failed = true;
                (void) QFile::remove(_databasePath);
            } else if (removeRetiredProviders) {
                _deleteRetiredProviders();
            }
        } else {
            _failed = true;
        }
        disconnectDB();
    } else {
        qCCritical(QGCTileCacheDatabaseLog) << "Could not find suitable cache directory.";
        _failed = true;
    }

    return !_failed;
}

void QGCTileCacheDatabase::_deleteRetiredProviders()
{
    _retiredTileSetsDeleted.clear();

    for (const int cacheId : UrlFactory::kRetiredCacheIds) {
        QGCSqlHelper::Transaction txn(_database());
        QList<DeletedTileSet> deletedSets;
        if (!txn.ok() || !_deleteTilesAndTheirTileSets(cacheId, &deletedSets) || !txn.commit()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete tiles of retired provider" << cacheId;
            continue;
        }
        for (const DeletedTileSet& set : std::as_const(deletedSets)) {
            _retiredTileSetsDeleted.append(set.name);
        }
    }
}

bool QGCTileCacheDatabase::connectDB()
{
    if (_connected) {
        disconnectDB();
    }

    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", _connectionName);
    db.setDatabaseName(_databasePath);
    _valid = db.open();
    if (_valid) {
        // Lets releaseFreePages() shrink the file. Only a new file takes the mode from this, and only before its first
        // table and its WAL mode; an existing one keeps its own until _rebuildIfMostlyFree().
        (void) QSqlQuery(db).exec(QStringLiteral("PRAGMA auto_vacuum = INCREMENTAL"));
        QGCSqlHelper::applySqlitePragmas(db);
        _connected = true;
    } else {
        qCCritical(QGCTileCacheDatabaseLog) << "Map Cache SQL error (open db):" << db.lastError();
        QSqlDatabase::removeDatabase(_connectionName);
    }
    return _valid;
}

void QGCTileCacheDatabase::disconnectDB()
{
    if (!_connected) {
        return;
    }
    _connected = false;

    if (!QCoreApplication::instance()) {
        return;
    }

    {
        QSqlDatabase db = QSqlDatabase::database(_connectionName, false);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(_connectionName);
}

bool QGCTileCacheDatabase::saveTile(const QString& hash, const QString& format, const QByteArray& img, const QString& type, quint64 tileSet)
{
    if (!_ensureConnected()) {
        return false;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for saveTile";
        return false;
    }

    QSqlQuery query(_database());
    if (!query.prepare(kSaveTileSql)) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare saveTile):" << query.lastError().text();
        return false;
    }
    query.addBindValue(hash);
    query.addBindValue(format);
    query.addBindValue(img);
    query.addBindValue(img.size());
    query.addBindValue(UrlFactory::cacheIdFromProviderType(type));
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (saveTile INSERT):" << query.lastError().text();
        return false;
    }

    if (!query.prepare("SELECT tileID FROM Tiles WHERE hash = ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare tile lookup):" << query.lastError().text();
        return false;
    }
    query.addBindValue(hash);
    if (!query.exec() || !query.next()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (tile lookup):" << query.lastError().text();
        return false;
    }
    const quint64 tileID = query.value(0).toULongLong();

    const quint64 setID = (tileSet == kInvalidTileSet) ? _getDefaultTileSet() : tileSet;
    if (setID == kInvalidTileSet) {
        qCWarning(QGCTileCacheDatabaseLog) << "Cannot save tile: no valid tile set";
        return false;
    }
    if (!query.prepare("INSERT OR IGNORE INTO SetTiles(tileID, setID) VALUES(?, ?)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare SetTiles):" << query.lastError().text();
        return false;
    }
    query.addBindValue(tileID);
    query.addBindValue(setID);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (add tile into SetTiles):" << query.lastError().text();
        return false;
    }

    if (tileSet != kInvalidTileSet) {
        if (!query.prepare(QStringLiteral("DELETE FROM TilesDownload WHERE setID = ? AND hash = ?"))) {
            qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare TilesDownload delete):" << query.lastError().text();
            return false;
        }
        query.addBindValue(setID);
        query.addBindValue(hash);
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (take tile off TilesDownload):" << query.lastError().text();
            return false;
        }
    }

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit saveTile transaction";
        return false;
    }

    qCDebug(QGCTileCacheDatabaseLog) << "HASH:" << hash;
    return true;
}

std::unique_ptr<QGCCacheTile> QGCTileCacheDatabase::getTile(const QString& hash)
{
    if (!_ensureConnected()) {
        return nullptr;
    }

    QSqlQuery query(_database());
    if (selectTile(query, hash)) {
        const QByteArray tileData = query.value(0).toByteArray();
        const QString format = query.value(1).toString();
        const QString type = UrlFactory::providerTypeFromCacheId(query.value(2).toInt());
        qCDebug(QGCTileCacheDatabaseLog) << "(Found in DB) HASH:" << hash;
        return std::make_unique<QGCCacheTile>(hash, tileData, format, type);
    }

    // A newer download may have found imagery, so a real tile always wins.
    if (query.prepare(QStringLiteral("SELECT setID FROM MissingTiles WHERE hash = ? LIMIT 1"))) {
        query.addBindValue(hash);
        if (query.exec() && query.next()) {
            return std::make_unique<QGCCacheTile>(hash, query.value(0).toULongLong());
        }
    }

    qCDebug(QGCTileCacheDatabaseLog) << "(NOT in DB) HASH:" << hash;
    return nullptr;
}

void QGCTileCacheDatabase::markTileUsed(const QString& hash)
{
    if (!_ensureConnected()) {
        return;
    }

    // Only pruneCache() reads the date, and only of tiles in no offline set. The others are left alone, as SQLite
    // writes the image of a tile again along with its date.
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QSqlQuery query(_database());
    if (query.prepare(QStringLiteral("UPDATE Tiles SET date = ? WHERE hash = ? AND date < ? AND NOT EXISTS "
                                     "(SELECT 1 FROM SetTiles S WHERE S.tileID = Tiles.tileID AND S.setID != ?)"))) {
        query.addBindValue(now);
        query.addBindValue(hash);
        query.addBindValue(now - kUseDateGranularitySecs);
        query.addBindValue(_getDefaultTileSet());
        if (query.exec()) {
            return;
        }
    }
    // A cache that cannot be written still serves its tiles
    qCDebug(QGCTileCacheDatabaseLog) << "Tile not marked as used:" << hash << query.lastError().text();
}

std::optional<quint64> QGCTileCacheDatabase::findTile(const QString& hash)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (selectTile(query, hash)) {
        return query.value(3).toULongLong();
    }

    return std::nullopt;
}

QList<TileSetRecord> QGCTileCacheDatabase::getTileSets()
{
    QList<TileSetRecord> records;
    if (!_ensureConnected()) {
        return records;
    }

    QSqlQuery query(_database());
    query.setForwardOnly(true);
    if (!query.exec("SELECT setID, name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, "
                    "minZoom, maxZoom, type, numTiles, defaultSet, date "
                    "FROM TileSets ORDER BY defaultSet DESC, name ASC")) {
        return records;
    }

    while (query.next()) {
        TileSetRecord rec;
        rec.setID = query.value(0).toULongLong();
        rec.name = query.value(1).toString();
        rec.mapTypeStr = query.value(2).toString();
        rec.topleftLat = query.value(3).toDouble();
        rec.topleftLon = query.value(4).toDouble();
        rec.bottomRightLat = query.value(5).toDouble();
        rec.bottomRightLon = query.value(6).toDouble();
        rec.minZoom = query.value(7).toInt();
        rec.maxZoom = query.value(8).toInt();
        rec.type = query.value(9).toInt();
        rec.numTiles = query.value(10).toUInt();
        rec.defaultSet = (query.value(11).toInt() != 0);
        rec.date = query.value(12).toULongLong();
        records.append(rec);
    }

    return records;
}

std::optional<quint64> QGCTileCacheDatabase::createTileSet(const QString& name, const QString& mapTypeStr, double topleftLat, double topleftLon, double bottomRightLat,
                                                           double bottomRightLon, int minZoom, int maxZoom, const QString& type, quint32 numTiles, const QString& sourceSuffix)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    // Its tiles would have no hash
    const int cacheId = UrlFactory::cacheIdFromProviderType(type);
    if (cacheId < 0) {
        return std::nullopt;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for createTileSet";
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (!query.prepare("INSERT INTO TileSets("
                       "name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, numTiles, date"
                       ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare createTileSet):" << query.lastError().text();
        return std::nullopt;
    }
    query.addBindValue(name);
    query.addBindValue(mapTypeStr);
    query.addBindValue(topleftLat);
    query.addBindValue(topleftLon);
    query.addBindValue(bottomRightLat);
    query.addBindValue(bottomRightLon);
    query.addBindValue(minZoom);
    query.addBindValue(maxZoom);
    query.addBindValue(cacheId);
    query.addBindValue(numTiles);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (add tileSet into TileSets):" << query.lastError().text();
        return std::nullopt;
    }

    const quint64 setID = query.lastInsertId().toULongLong();

    // Process tiles in streaming batches to avoid holding all coordinates in memory
    constexpr int kHashBatchSize = 500;

    struct TileCoord
    {
        int x, y;
        QString hash;
    };

    auto processBatch = [&](const QList<TileCoord>& tiles, int z) -> bool {
        QHash<QString, quint64> existingTiles;
        QSqlQuery lookup(_database());
        lookup.setForwardOnly(true);
        if (lookup.prepare(QStringLiteral("SELECT hash, tileID FROM Tiles WHERE hash IN (%1)").arg(QGCSqlHelper::placeholders(static_cast<int>(tiles.size()))))) {
            for (const auto& tc : tiles) {
                lookup.addBindValue(tc.hash);
            }
            if (lookup.exec()) {
                while (lookup.next()) {
                    existingTiles.insert(lookup.value(0).toString(), lookup.value(1).toULongLong());
                }
            }
        }

        for (const auto& tc : tiles) {
            auto it = existingTiles.find(tc.hash);
            if (it != existingTiles.end()) {
                if (!query.prepare("INSERT OR IGNORE INTO SetTiles(tileID, setID) VALUES(?, ?)")) {
                    return false;
                }
                query.addBindValue(it.value());
                query.addBindValue(setID);
                if (!query.exec()) {
                    qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (add tile into SetTiles):" << query.lastError().text();
                    return false;
                }
            } else {
                if (!query.prepare("INSERT OR IGNORE INTO TilesDownload(setID, hash, type, x, y, z, state) VALUES(?, ?, ?, ?, ?, ?, ?)")) {
                    return false;
                }
                query.addBindValue(setID);
                query.addBindValue(tc.hash);
                query.addBindValue(cacheId);
                query.addBindValue(tc.x);
                query.addBindValue(tc.y);
                query.addBindValue(z);
                query.addBindValue(static_cast<int>(QGCTile::StatePending));
                if (!query.exec()) {
                    qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (add tile into TilesDownload):" << query.lastError().text();
                    return false;
                }
            }
        }
        return true;
    };

    for (int z = minZoom; z <= maxZoom; z++) {
        const QGCTileSet set = UrlFactory::getTileCount(z, topleftLon, topleftLat, bottomRightLon, bottomRightLat, type);
        if (set.tileCount == 0) {
            // A provider may have no imagery at this level, and its empty set still has
            // zero-valued bounds, which the loops below would take as the single tile (0, 0, z).
            continue;
        }

        QList<TileCoord> batch;
        batch.reserve(kHashBatchSize);

        for (int x = set.tileX0; x <= set.tileX1; x++) {
            for (int y = set.tileY0; y <= set.tileY1; y++) {
                batch.append({x, y, UrlFactory::getTileHash(type, x, y, z, sourceSuffix)});

                if (batch.size() >= kHashBatchSize) {
                    if (!processBatch(batch, z)) {
                        return std::nullopt;
                    }
                    batch.clear();
                }
            }
        }

        if (!batch.isEmpty()) {
            if (!processBatch(batch, z)) {
                return std::nullopt;
            }
        }
    }

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit createTileSet transaction";
        return std::nullopt;
    }

    return setID;
}

bool QGCTileCacheDatabase::deleteTileSet(quint64 id)
{
    if (!_ensureConnected()) {
        return false;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for deleteTileSet";
        return false;
    }

    QSqlQuery query(_database());

    // Delete download queue entries first
    if (!query.prepare("DELETE FROM TilesDownload WHERE setID = ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare download delete:" << query.lastError().text();
        return false;
    }
    query.addBindValue(id);
    if (!query.exec()) {
        return false;
    }

    // Delete the tiles of no other set, which the set-tile links tell. In one statement: a set can hold more tiles
    // than a statement can have parameters.
    if (!query.prepare(QStringLiteral("DELETE FROM Tiles WHERE tileID IN (%1)").arg(kUniqueTilesSubquery))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare unique tiles delete:" << query.lastError().text();
        return false;
    }
    query.addBindValue(id);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete unique tiles:" << query.lastError().text();
        return false;
    }

    // Remove set-tile links
    if (!query.prepare("DELETE FROM SetTiles WHERE setID = ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare SetTiles delete:" << query.lastError().text();
        return false;
    }
    query.addBindValue(id);
    if (!query.exec()) {
        return false;
    }

    // Delete the tile set itself
    if (!query.prepare("DELETE FROM TileSets WHERE setID = ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare TileSets delete:" << query.lastError().text();
        return false;
    }
    query.addBindValue(id);
    if (!query.exec()) {
        return false;
    }

    if (id == _defaultSet) {
        _defaultSet = kInvalidTileSet;
    }

    return txn.commit();
}

bool QGCTileCacheDatabase::renameTileSet(quint64 setID, const QString& newName)
{
    if (!_ensureConnected()) {
        return false;
    }

    QSqlQuery query(_database());
    if (!query.prepare("UPDATE TileSets SET name = ? WHERE setID = ?")) {
        return false;
    }
    query.addBindValue(newName);
    query.addBindValue(setID);
    return query.exec();
}

std::optional<quint64> QGCTileCacheDatabase::findTileSetID(const QString& name)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (!query.prepare("SELECT setID FROM TileSets WHERE name = ?")) {
        return std::nullopt;
    }
    query.addBindValue(name);
    if (query.exec() && query.next()) {
        return query.value(0).toULongLong();
    }

    return std::nullopt;
}

bool QGCTileCacheDatabase::deleteCachedTiles()
{
    if (!_ensureConnected()) {
        return false;
    }

    // DataVersions stays: tiles downloaded from here on are of the versions it records, and
    // without them the next version check would take those tiles for whatever is published then
    QSqlQuery query(_database());
    if (!query.prepare(QStringLiteral("DELETE FROM Tiles WHERE tileID IN (%1)").arg(kUniqueTilesSubquery))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare cached tiles delete:" << query.lastError().text();
        return false;
    }
    query.addBindValue(_getDefaultTileSet());
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete cached tiles:" << query.lastError().text();
        return false;
    }
    return true;
}

QList<QGCTile> QGCTileCacheDatabase::getTileDownloadList(quint64 setID, int count, const QString& initialSource)
{
    QList<QGCTile> tiles;
    if (!_ensureConnected()) {
        return tiles;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for getTileDownloadList";
        return tiles;
    }

    QSqlQuery query(_database());
    if (!initialSource.isEmpty()) {
        // Bind the entire queue before the first request. A set with cached tiles already has a source.
        if (query.prepare(QStringLiteral("UPDATE TilesDownload SET hash = substr(hash, 1, :length) || :source "
                                         "WHERE setID = :id AND substr(hash, :length + 1) != :source "
                                         "AND NOT EXISTS (SELECT 1 FROM SetTiles WHERE setID = :id)"))) {
            query.bindValue(QStringLiteral(":length"), UrlFactory::kHashLengthWithoutSource);
            query.bindValue(QStringLiteral(":source"), initialSource);
            query.bindValue(QStringLiteral(":id"), setID);
            (void) query.exec();
        }
        if (query.lastError().isValid()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to set the download source:" << query.lastError().text();
        }
    }
    if (!query.prepare("SELECT hash, type, x, y, z FROM TilesDownload WHERE setID = ? AND state = ? LIMIT ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare tile download list query:" << query.lastError().text();
        return tiles;
    }
    query.addBindValue(setID);
    query.addBindValue(static_cast<int>(QGCTile::StatePending));
    query.addBindValue(count);
    if (!query.exec()) {
        return tiles;
    }

    while (query.next()) {
        QGCTile tile;
        tile.hash = query.value(0).toString();
        tile.type = query.value(1).toInt();
        tile.x = query.value(2).toInt();
        tile.y = query.value(3).toInt();
        tile.z = query.value(4).toInt();
        tiles.append(std::move(tile));
    }

    if (!tiles.isEmpty()) {
        if (query.prepare(QStringLiteral("UPDATE TilesDownload SET state = ? WHERE setID = ? AND hash IN (%1)").arg(QGCSqlHelper::placeholders(static_cast<int>(tiles.size()))))) {
            query.addBindValue(static_cast<int>(QGCTile::StateDownloading));
            query.addBindValue(setID);
            for (qsizetype i = 0; i < tiles.size(); i++) {
                query.addBindValue(tiles[i].hash);
            }
            if (!query.exec()) {
                qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (batch set TilesDownload state):" << query.lastError().text();
                tiles.clear();
                return tiles;
            }
        }
    }

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit getTileDownloadList transaction";
        tiles.clear();
    }

    return tiles;
}

bool QGCTileCacheDatabase::updateTileDownloadState(quint64 setID, int state, const QString& hash)
{
    if (!_ensureConnected()) {
        return false;
    }

    QSqlQuery query(_database());
    if (!query.prepare("UPDATE TilesDownload SET state = ? WHERE setID = ? AND hash = ?")) {
        return false;
    }
    query.addBindValue(state);
    query.addBindValue(setID);
    query.addBindValue(hash);

    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Error:" << query.lastError().text();
        return false;
    }

    return true;
}

bool QGCTileCacheDatabase::updateAllTileDownloadStates(quint64 setID, int state)
{
    if (!_ensureConnected()) {
        return false;
    }

    QSqlQuery query(_database());
    if (!query.prepare("UPDATE TilesDownload SET state = ? WHERE setID = ?")) {
        return false;
    }
    query.addBindValue(state);
    query.addBindValue(setID);

    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Error:" << query.lastError().text();
        return false;
    }

    return true;
}

std::optional<QGCTile> QGCTileCacheDatabase::getSavedTile(quint64 setID)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (!query.prepare(QStringLiteral("SELECT hash, type FROM Tiles INNER JOIN SetTiles USING(tileID) WHERE setID = ? LIMIT 1"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare getSavedTile:" << query.lastError().text();
        return std::nullopt;
    }
    query.addBindValue(setID);
    if (!query.exec() || !query.next()) {
        return std::nullopt;
    }

    QGCTile tile;
    tile.hash = query.value(0).toString();
    tile.type = query.value(1).toInt();
    if (tile.hash.size() < UrlFactory::kHashLengthWithoutSource) {
        return std::nullopt;
    }
    const QStringView coordinates = QStringView(tile.hash).sliced(UrlFactory::kHashCacheIdDigits);
    tile.x = coordinates.first(UrlFactory::kHashXYDigits).toInt();
    tile.y = coordinates.sliced(UrlFactory::kHashXYDigits, UrlFactory::kHashXYDigits).toInt();
    tile.z = coordinates.sliced(2 * UrlFactory::kHashXYDigits, UrlFactory::kHashZoomDigits).toInt();
    return tile;
}

bool QGCTileCacheDatabase::dropMissingTiles(quint64 setID)
{
    if (!_ensureConnected()) {
        return false;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for dropMissingTiles";
        return false;
    }

    QSqlQuery query(_database());
    for (const char* const sql :
         {"INSERT OR IGNORE INTO MissingTiles(setID, hash) SELECT setID, hash FROM TilesDownload WHERE state = ? AND setID = ?",
          "UPDATE TileSets SET numTiles = MAX(0, numTiles - (SELECT COUNT(*) FROM TilesDownload D WHERE D.setID = TileSets.setID AND D.state = ?)) "
          "WHERE setID = ?",
          "DELETE FROM TilesDownload WHERE state = ? AND setID = ?"}) {
        if (!query.prepare(QLatin1String(sql))) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare dropMissingTiles:" << query.lastError().text();
            return false;
        }
        query.addBindValue(static_cast<int>(QGCTile::StateMissing));
        query.addBindValue(setID);
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to drop missing tiles:" << query.lastError().text();
            return false;
        }
    }

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit dropMissingTiles transaction";
        return false;
    }
    return true;
}

bool QGCTileCacheDatabase::pruneCache(quint64 amount)
{
    if (!_ensureConnected()) {
        return false;
    }

    quint64 remaining = amount;
    while (remaining > 0) {
        QSqlQuery query(_database());
        query.setForwardOnly(true);
        if (!query.prepare(QStringLiteral("SELECT tileID, size, hash FROM Tiles WHERE tileID IN (%1) ORDER BY date ASC LIMIT ?").arg(kUniqueTilesSubquery))) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare prune query:" << query.lastError().text();
            return false;
        }
        query.addBindValue(_getDefaultTileSet());
        query.addBindValue(kPruneBatchSize);
        if (!query.exec()) {
            return false;
        }

        QList<quint64> tileIDs;
        while (query.next() && (remaining > 0)) {
            tileIDs << query.value(0).toULongLong();
            const quint64 sz = query.value(1).toULongLong();
            remaining = (sz >= remaining) ? 0 : remaining - sz;
            qCDebug(QGCTileCacheDatabaseLog) << "HASH:" << query.value(2).toString();
        }

        if (tileIDs.isEmpty()) {
            break;
        }

        QGCSqlHelper::Transaction txn(_database());
        if (!txn.ok()) {
            return false;
        }

        if (!_deleteTilesByIDs(tileIDs)) {
            return false;
        }

        if (!txn.commit()) {
            return false;
        }
    }

    return true;
}

qint64 QGCTileCacheDatabase::_pragmaValue(const QString& name) const
{
    QSqlQuery query(_database());
    return (query.exec(QStringLiteral("PRAGMA %1").arg(name)) && query.next()) ? query.value(0).toLongLong() : 0;
}

qint64 QGCTileCacheDatabase::releaseFreePages(int maxPages)
{
    if (!_ensureConnected()) {
        return 0;
    }
    if (_pragmaValue(QStringLiteral("auto_vacuum")) != kIncrementalAutoVacuum) {
        _rebuildIfMostlyFree();
        return 0;
    }
    const qint64 freePages = _pragmaValue(QStringLiteral("freelist_count"));
    if (freePages <= 0) {
        return 0;
    }

    QGCSqlHelper::Transaction txn(_database());
    QSqlQuery query(_database());
    // SQLite releases one page for each step of the pragma, and Qt steps a statement without result columns once
    bool released = txn.ok() && query.prepare(QStringLiteral("PRAGMA incremental_vacuum(1)"));
    for (qint64 pages = qMin<qint64>(maxPages, freePages); released && (pages > 0); pages--) {
        released = query.exec();
    }
    // The statement is still in its first step, and a transaction cannot commit with a statement in progress
    query.finish();
    if (!released || !txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to release unused pages:" << query.lastError().text();
        return 0;
    }

    const qint64 pagesLeft = _pragmaValue(QStringLiteral("freelist_count"));
    if (pagesLeft == 0) {
        _checkpoint();
    }
    return pagesLeft;
}

void QGCTileCacheDatabase::_rebuildIfMostlyFree()
{
    // Rebuilding writes the used pages twice, so it has to free more than it writes
    if (_pragmaValue(QStringLiteral("freelist_count")) <= (_pragmaValue(QStringLiteral("page_count")) / 2)) {
        return;
    }
    QSqlQuery query(_database());
    if (!query.exec(QStringLiteral("PRAGMA auto_vacuum = INCREMENTAL")) || !query.exec(QStringLiteral("VACUUM"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to rebuild the tile cache database:" << query.lastError().text();
        return;
    }
    query.finish();
    _checkpoint();
}

void QGCTileCacheDatabase::_checkpoint()
{
    // The file only shrinks when the write-ahead log is written into it
    QSqlQuery query(_database());
    if (!query.exec(QStringLiteral("PRAGMA wal_checkpoint(PASSIVE)"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to checkpoint the write-ahead log:" << query.lastError().text();
    }
}

std::optional<bool> QGCTileCacheDatabase::updateDataVersion(const QString& type, const QString& version, QList<DeletedTileSet>* deletedSets)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    const int cacheId = UrlFactory::cacheIdFromProviderType(type);
    if (cacheId < 0) {
        return std::nullopt;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (!query.prepare(QStringLiteral("SELECT version FROM DataVersions WHERE provider = ?"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare data version lookup:" << query.lastError().text();
        return std::nullopt;
    }
    query.addBindValue(type);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to read the data version:" << query.lastError().text();
        return std::nullopt;
    }
    const bool recorded = query.next();
    if (recorded && (query.value(0).toString() == version)) {
        return false;
    }

    // With no version recorded there is nothing to delete: no tile is fetched before a version is
    // recorded, a reset keeps the version, and an import never adds tiles of an unknown one. A
    // cache from before those rules keeps the tiles it holds.
    bool tilesDeleted = false;
    QList<DeletedTileSet> setsDeleted;
    if (recorded) {
        const std::optional<quint64> deletedCount = _deleteTilesAndTheirTileSets(cacheId, &setsDeleted);
        if (!deletedCount) {
            return std::nullopt;
        }
        tilesDeleted = *deletedCount > 0;
    }

    if (!query.prepare(QStringLiteral("INSERT OR REPLACE INTO DataVersions(provider, version) VALUES(?, ?)"))) {
        return std::nullopt;
    }
    query.addBindValue(type);
    query.addBindValue(version);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to record the data version:" << query.lastError().text();
        return std::nullopt;
    }

    if (!txn.commit()) {
        return std::nullopt;
    }
    if (deletedSets) {
        *deletedSets = setsDeleted;
    }
    return tilesDeleted;
}

void QGCTileCacheDatabase::deleteBingNoTileTiles()
{
    if (!_ensureConnected()) {
        return;
    }

    QSettings settings;
    if (settings.value(QLatin1String(kBingNoTileDoneKey), false).toBool()) {
        return;
    }

    QFile file(QStringLiteral(":/res/BingNoTileBytes.dat"));
    if (!file.open(QFile::ReadOnly)) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to Open File" << file.fileName() << ":" << file.errorString();
        return;
    }

    const QByteArray noTileBytes = file.readAll();
    file.close();

    QSqlQuery query(_database());
    query.setForwardOnly(true);
    // An offline set needs the placeholder to fall back to its saved parent without a network request.
    if (!query.prepare("SELECT tileID, hash FROM Tiles WHERE LENGTH(tile) = ? AND tile = ? "
                       "AND NOT EXISTS (SELECT 1 FROM SetTiles JOIN TileSets USING(setID) WHERE SetTiles.tileID = Tiles.tileID AND defaultSet = 0)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare Bing no-tile query";
        return;
    }
    query.addBindValue(noTileBytes.length());
    query.addBindValue(noTileBytes);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "query failed";
        return;
    }

    QList<quint64> idsToDelete;
    while (query.next()) {
        idsToDelete.append(query.value(0).toULongLong());
        qCDebug(QGCTileCacheDatabaseLog) << "HASH:" << query.value(1).toString();
    }

    if (idsToDelete.isEmpty()) {
        settings.setValue(QLatin1String(kBingNoTileDoneKey), true);
        return;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        return;
    }

    bool allSucceeded = true;
    for (qsizetype offset = 0; offset < idsToDelete.size(); offset += kPruneBatchSize) {
        const qsizetype batchEnd = qMin(offset + static_cast<qsizetype>(kPruneBatchSize), idsToDelete.size());
        const QList<quint64> batch = idsToDelete.mid(offset, batchEnd - offset);
        if (!_deleteTilesByIDs(batch)) {
            allSucceeded = false;
            break;
        }
    }

    if (allSucceeded && txn.commit()) {
        settings.setValue(QLatin1String(kBingNoTileDoneKey), true);
    }
}

void QGCTileCacheDatabase::adoptTilesWithoutSource(const QHash<int, QString>& sourceSuffixes)
{
    if (sourceSuffixes.isEmpty() || !_ensureConnected()) {
        return;
    }

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for adoptTilesWithoutSource";
        return;
    }

    // The range lets the queries use the index of the hashes
    const QString withoutSource = QStringLiteral("%1.hash >= :first AND %1.hash < :end AND LENGTH(%1.hash) = :length");
    const QStringList statements = {
        // Where the cache has a tile of this source already, that one stays, and is of the sets of the other as well
        QStringLiteral("INSERT OR IGNORE INTO SetTiles(tileID, setID) SELECT kept.tileID, SetTiles.setID FROM Tiles "
                       "INNER JOIN Tiles AS kept ON kept.hash = Tiles.hash || :suffix INNER JOIN SetTiles ON SetTiles.tileID = Tiles.tileID WHERE ") +
            withoutSource.arg(QStringLiteral("Tiles")),
        QStringLiteral("DELETE FROM Tiles WHERE EXISTS (SELECT 1 FROM Tiles AS kept WHERE kept.hash = Tiles.hash || :suffix) AND ") + withoutSource.arg(QStringLiteral("Tiles")),
        QStringLiteral("UPDATE Tiles SET hash = hash || :suffix WHERE ") + withoutSource.arg(QStringLiteral("Tiles")),
        QStringLiteral("UPDATE OR IGNORE TilesDownload SET hash = hash || :suffix WHERE ") + withoutSource.arg(QStringLiteral("TilesDownload")),
    };
    const auto firstHash = [](int cacheId) { return QStringLiteral("%1").arg(cacheId, UrlFactory::kHashCacheIdDigits, 10, QLatin1Char('0')); };
    QSqlQuery query(_database());
    for (auto it = sourceSuffixes.cbegin(); it != sourceSuffixes.cend(); ++it) {
        for (const QString& statement : statements) {
            if (!query.prepare(statement)) {
                qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare adoptTilesWithoutSource:" << query.lastError().text();
                return;
            }
            query.bindValue(QStringLiteral(":suffix"), it.value());
            query.bindValue(QStringLiteral(":first"), firstHash(it.key()));
            query.bindValue(QStringLiteral(":end"), firstHash(it.key() + 1));
            query.bindValue(QStringLiteral(":length"), UrlFactory::kHashLengthWithoutSource);
            if (!query.exec()) {
                qCWarning(QGCTileCacheDatabaseLog) << "Failed to give tiles a source:" << query.lastError().text();
                return;
            }
        }
    }

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit adoptTilesWithoutSource transaction";
    }
}

TotalsResult QGCTileCacheDatabase::computeTotals()
{
    TotalsResult result;
    if (!_ensureConnected()) {
        return result;
    }

    QSqlQuery query(_database());

    if (query.exec("SELECT COUNT(size), SUM(size) FROM Tiles") && query.next()) {
        result.totalCount = query.value(0).toUInt();
        result.totalSize = query.value(1).toULongLong();
    }

    if (!query.prepare(QStringLiteral("SELECT COUNT(size), SUM(size) FROM Tiles WHERE tileID IN (%1)").arg(kUniqueTilesSubquery))) {
        return result;
    }
    query.addBindValue(_getDefaultTileSet());
    if (query.exec() && query.next()) {
        result.defaultCount = query.value(0).toUInt();
        result.defaultSize = query.value(1).toULongLong();
    }

    return result;
}

SetTotalsResult QGCTileCacheDatabase::computeSetTotals(quint64 setID, bool isDefault, quint32 totalTileCount, const QString& type)
{
    SetTotalsResult result;

    if (isDefault) {
        TotalsResult totals = computeTotals();
        result.savedTileCount = totals.totalCount;
        result.savedTileSize = totals.totalSize;
        result.totalTileSize = totals.totalSize;
        result.uniqueTileCount = totals.defaultCount;
        result.uniqueTileSize = totals.defaultSize;
        return result;
    }

    if (!_ensureConnected()) {
        return result;
    }

    QSqlQuery subquery(_database());
    if (!subquery.prepare("SELECT COUNT(size), SUM(size) FROM Tiles A INNER JOIN SetTiles B ON A.tileID = B.tileID WHERE B.setID = ?")) {
        return result;
    }
    subquery.addBindValue(setID);
    if (!subquery.exec() || !subquery.next()) {
        return result;
    }

    result.savedTileCount = subquery.value(0).toUInt();
    result.savedTileSize = subquery.value(1).toULongLong();

    quint64 avg = UrlFactory::averageSizeForType(type);
    if (avg == 0) {
        avg = 4096;
    }
    if (totalTileCount <= result.savedTileCount) {
        result.totalTileSize = result.savedTileSize;
    } else {
        if ((result.savedTileCount > 10) && result.savedTileSize) {
            avg = result.savedTileSize / result.savedTileCount;
        }
        result.totalTileSize = avg * totalTileCount;
    }

    quint32 dbUniqueCount = 0;
    quint64 dbUniqueSize = 0;
    if (subquery.prepare(QStringLiteral("SELECT COUNT(size), SUM(size) FROM Tiles WHERE tileID IN (%1)").arg(kUniqueTilesSubquery))) {
        subquery.addBindValue(setID);
        if (subquery.exec() && subquery.next()) {
            dbUniqueCount = subquery.value(0).toUInt();
            dbUniqueSize = subquery.value(1).toULongLong();
        }
    } else {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare unique tiles query:" << subquery.lastError().text();
    }

    if (dbUniqueCount > 0) {
        result.uniqueTileCount = dbUniqueCount;
        result.uniqueTileSize = dbUniqueSize;
    } else {
        const quint32 estimatedCount = (totalTileCount > result.savedTileCount) ? (totalTileCount - result.savedTileCount) : 0;
        result.uniqueTileCount = estimatedCount;
        result.uniqueTileSize = estimatedCount * avg;
    }

    return result;
}

void QGCTileCacheDatabase::_removeDatabaseFiles(const QString& path)
{
    for (const char* const suffix : {"", "-wal", "-shm"}) {
        (void) QFile::remove(path + QLatin1String(suffix));
    }
}

bool QGCTileCacheDatabase::_canReplaceCache(const QString& path)
{
    const QGCSqlHelper::ScopedConnection file(path, /*readOnly=*/true, QStringLiteral("QGeoTileImportSession"));
    if (!file.isValid()) {
        return false;
    }
    QSqlDatabase db = file.database();
    QSqlQuery query(db);
    if (QGCSqlHelper::userVersion(db) != kSchemaVersion) {
        return false;
    }
    // Opening an older cache adds the optional tables, but cannot repair missing columns.
    const QStringList tables = db.tables();
    const auto readable = [&](const QString& table, const QString& columns, bool optional = false) {
        if (!tables.contains(table, Qt::CaseInsensitive)) {
            return optional;
        }
        return query.exec(QStringLiteral("SELECT %1 FROM %2 LIMIT 0").arg(columns, table));
    };
    return readable("Tiles", "tileID, hash, format, tile, size, type, date") &&
        readable("TileSets", "setID, name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, numTiles, defaultSet, date") &&
        readable("SetTiles", "setID, tileID") && readable("TilesDownload", "setID, hash, type, x, y, z, state", true) && readable("MissingTiles", "setID, hash", true) &&
        readable("DataVersions", "provider, version", true) && readable("TileSetAttributions", "setID, attribution", true);
}

DatabaseResult QGCTileCacheDatabase::importSetsReplace(const QString& path, ProgressCallback progressCb)
{
    DatabaseResult result;
    const QString backupPath = _databasePath + QStringLiteral(".bak");
    const QString copyPath = _databasePath + QStringLiteral(".import");
    const QString importPath = QFileInfo(path).canonicalFilePath();
    for (const QString& ownPath : {_databasePath, backupPath, copyPath}) {
        if (!importPath.isEmpty() && (importPath == QFileInfo(ownPath).canonicalFilePath())) {
            result.errorString = "Import path must differ from the active database";
            return result;
        }
    }
    // Copied next to the cache first: an unreadable file or a full disk then leaves the cache untouched
    _removeDatabaseFiles(copyPath);
    const auto removeCopy = qScopeGuard([&copyPath] { _removeDatabaseFiles(copyPath); });
    if (!QFile::copy(path, copyPath)) {
        result.errorString = "Failed to copy import database";
        return result;
    }
    // The copy has the permissions of the file, which can be read-only
    (void) QFile::setPermissions(copyPath, QFile::permissions(copyPath) | QFile::ReadOwner | QFile::WriteOwner);
    // init() would discard the tiles of a file of another schema version, and make an empty cache of any other database.
    // The copy is checked, because opening a database can leave a write-ahead log next to it.
    if (!_canReplaceCache(copyPath)) {
        result.errorString = "The file is not a tile cache that this version of QGroundControl can read";
        return result;
    }
    if (progressCb) {
        progressCb(25);
    }

    const QHash<int, QString> ownDataVersions = _recordedDataVersions(_database());
    _defaultSet = kInvalidTileSet;
    disconnectDB();
    _removeDatabaseFiles(backupPath);
    const bool hasBackup = QFile::rename(_databasePath, backupPath);
    const bool cacheMovedAway = hasBackup || !QFile::exists(_databasePath);
    if (!cacheMovedAway) {
        result.errorString = "Failed to back up the tile cache database";
    } else if (!QFile::rename(copyPath, _databasePath)) {
        result.errorString = "Failed to copy import database";
    } else if (!_init(/*removeRetiredProviders=*/false)) {
        result.errorString = "Failed to initialize tile cache database after import";
    } else if (!connectDB()) {
        result.errorString = "Failed to connect to tile cache database after import";
    } else {
        if (progressCb) {
            progressCb(50);
        }
        QSqlQuery remaining(_database());
        if (!_filterReplacement(ownDataVersions, result)) {
            result.errorString = "Failed to remove incompatible map tiles";
        } else if (!remaining.exec(QStringLiteral("SELECT 1 FROM Tiles JOIN SetTiles USING(tileID) JOIN TileSets USING(setID) WHERE length(tile) > 0 LIMIT 1")) ||
                   !remaining.next()) {
            result.errorString = "The file contains no compatible map tiles";
        }
    }

    result.success = result.errorString.isEmpty();
    if (result.success) {
        _removeDatabaseFiles(backupPath);
    } else {
        _defaultSet = kInvalidTileSet;
        disconnectDB();
        if (cacheMovedAway) {
            _removeDatabaseFiles(_databasePath);
        }
        if (hasBackup && !QFile::rename(backupPath, _databasePath)) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to restore the tile cache from" << backupPath;
        }
        if (init()) {
            (void) connectDB();
        }
    }
    if (progressCb) {
        progressCb(100);
    }
    return result;
}

DatabaseResult QGCTileCacheDatabase::importSetsMerge(const QString& path, ProgressCallback progressCb)
{
    DatabaseResult result;
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(_databasePath).canonicalFilePath()) {
        result.errorString = "Import path must differ from the active database";
        return result;
    }
    if (!_ensureConnected()) {
        result.errorString = "Database not connected";
        return result;
    }

    QGCSqlHelper::ScopedConnection importDB(path, /*readOnly=*/true, QStringLiteral("QGeoTileImportSession"));
    if (!importDB.isValid()) {
        result.errorString = "Error opening import database";
        return result;
    }

    QSqlQuery query(importDB.database());
    quint64 tileCount = 0;
    int lastProgress = -1;
    bool tilesImported = false;
    const QSet<int> skippedTypes = _typesNotToImport(importDB.database(), _recordedDataVersions(_database()));
    if (!query.exec(QStringLiteral("SELECT type, COUNT(*) FROM Tiles GROUP BY type"))) {
        result.errorString = "Failed to read the tiles in the imported database";
        return result;
    }
    while (query.next()) {
        const int type = query.value(0).toInt();
        const quint64 count = query.value(1).toULongLong();
        if (skippedTypes.contains(type)) {
            result.tilesLeftOut += count;
        } else {
            result.importedTypes.insert(type);
            tileCount += count;
        }
    }

    // Even a set with no tiles yet should be named.
    if (query.exec(QStringLiteral("SELECT name, type FROM TileSets WHERE defaultSet = 0 ORDER BY name"))) {
        while (query.next()) {
            if (skippedTypes.contains(query.value(1).toInt())) {
                result.setsLeftOut.append(query.value(0).toString());
            }
        }
    } else {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to find the tile sets an import leaves out:" << query.lastError().text();
    }

    if (tileCount > 0) {
        // Allocate new IDs in import order so overlapping maps keep their stacking order.
        if (query.exec("SELECT * FROM TileSets ORDER BY defaultSet DESC, setID ASC")) {
            quint64 currentCount = 0;
            while (query.next()) {
                QString name = query.value("name").toString();
                const quint64 setID = query.value("setID").toULongLong();
                const QString mapType = query.value("typeStr").toString();
                const double topleftLat = query.value("topleftLat").toDouble();
                const double topleftLon = query.value("topleftLon").toDouble();
                const double bottomRightLat = query.value("bottomRightLat").toDouble();
                const double bottomRightLon = query.value("bottomRightLon").toDouble();
                const int minZoom = query.value("minZoom").toInt();
                const int maxZoom = query.value("maxZoom").toInt();
                const int type = query.value("type").toInt();
                const quint32 numTiles = query.value("numTiles").toUInt();
                const int defaultSet = query.value("defaultSet").toInt();

                if ((defaultSet == 0) && skippedTypes.contains(type)) {
                    continue;
                }
                quint64 insertSetID = _getDefaultTileSet();

                // Wrap each set creation + tile copy in a single transaction
                QGCSqlHelper::Transaction txn(_database());
                if (!txn.ok()) {
                    result.errorString = "Failed to start transaction for import set";
                    break;
                }

                if (defaultSet == 0) {
                    name = _deduplicateSetName(name);
                    QSqlQuery cQuery(_database());
                    if (!cQuery.prepare("INSERT INTO TileSets("
                                        "name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, numTiles, defaultSet, date"
                                        ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")) {
                        result.errorString = "Error preparing tile set insert";
                        break;
                    }
                    cQuery.addBindValue(name);
                    cQuery.addBindValue(mapType);
                    cQuery.addBindValue(topleftLat);
                    cQuery.addBindValue(topleftLon);
                    cQuery.addBindValue(bottomRightLat);
                    cQuery.addBindValue(bottomRightLon);
                    cQuery.addBindValue(minZoom);
                    cQuery.addBindValue(maxZoom);
                    cQuery.addBindValue(type);
                    cQuery.addBindValue(numTiles);
                    cQuery.addBindValue(defaultSet);
                    cQuery.addBindValue(QDateTime::currentSecsSinceEpoch());
                    if (!cQuery.exec()) {
                        result.errorString = "Error adding imported tile set to database";
                        break;
                    }
                    insertSetID = cQuery.lastInsertId().toULongLong();
                    _copyAttribution(importDB.database(), setID, _database(), insertSetID);
                    if (!copyMissingTiles(importDB.database(), setID, _database(), insertSetID)) {
                        result.errorString = "Error importing missing tile locations";
                        break;
                    }
                }

                quint64 tilesIterated = 0;
                const quint64 tilesSaved =
                    _copyTilesForSet(importDB.database(), setID, insertSetID, currentCount, tileCount, lastProgress, progressCb, &tilesIterated, skippedTypes, false);
                if (tilesSaved > 0) {
                    tilesImported = true;
                    QSqlQuery cQuery(_database());
                    if (cQuery.prepare("SELECT COUNT(size) FROM Tiles A INNER JOIN SetTiles B ON A.tileID = B.tileID WHERE B.setID = ?")) {
                        cQuery.addBindValue(insertSetID);
                        if (cQuery.exec() && cQuery.next()) {
                            const quint64 count = cQuery.value(0).toULongLong();
                            if (cQuery.prepare("UPDATE TileSets SET numTiles = ? WHERE setID = ?")) {
                                cQuery.addBindValue(count);
                                cQuery.addBindValue(insertSetID);
                                (void) cQuery.exec();
                            }
                        }
                    }
                }

                if (!txn.commit()) {
                    qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit import transaction for set:" << name;
                    continue;
                }

                if (tilesIterated > tilesSaved) {
                    const quint64 alreadyExisting = tilesIterated - tilesSaved;
                    tileCount = (alreadyExisting < tileCount) ? tileCount - alreadyExisting : 0;
                }

                if ((tilesSaved == 0) && (defaultSet == 0)) {
                    qCDebug(QGCTileCacheDatabaseLog) << "No unique tiles in" << name << "Removing it.";
                    deleteTileSet(insertSetID);
                }
            }
        } else {
            result.errorString = "No tile set in database";
        }
    }

    // When tiles or sets were left out, that is what the user is told
    if (!tilesImported && (result.tilesLeftOut == 0) && result.setsLeftOut.isEmpty() && result.errorString.isEmpty()) {
        result.errorString = "No unique tiles in imported database";
    }
    result.success = result.errorString.isEmpty();
    return result;
}

bool QGCTileCacheDatabase::isMBTiles(const QString& path)
{
    const QGCSqlHelper::ScopedConnection file(path, /*readOnly=*/true, QStringLiteral("QGeoTileImportSession"));
    if (!file.isValid()) {
        return false;
    }
    // Of a table or a view. The table of this name in a tile cache has no such column.
    QSqlQuery query(file.database());
    return query.exec(QStringLiteral("SELECT 1 FROM pragma_table_info('tiles') WHERE name = 'tile_data'")) && query.next();
}

DatabaseResult QGCTileCacheDatabase::importMBTiles(const QString& path, const QString& setName, bool replace, const ProgressCallback& progressCb)
{
    DatabaseResult result;
    if (!_ensureConnected()) {
        result.errorString = "Database not connected";
        return result;
    }
    const QString mapType = QString::fromLatin1(ImportedMapProvider::kProviderKey);
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(mapType);
    const QGCSqlHelper::ScopedConnection file(path, /*readOnly=*/true, QStringLiteral("QGeoTileImportSession"));
    if (!provider || !file.isValid()) {
        result.errorString = "Error opening import database";
        return result;
    }

    QSqlQuery source(file.database());
    source.setForwardOnly(true);
    std::optional<TileArea> area;
    QString attribution;
    if (source.exec(QStringLiteral("SELECT name, value FROM metadata WHERE name IN ('attribution', 'bounds', 'format')"))) {
        while (source.next()) {
            const QString name = source.value(0).toString();
            const QString value = source.value(1).toString();
            if (name == QStringLiteral("attribution")) {
                attribution = value.trimmed();
            } else if (name == QStringLiteral("bounds")) {
                area = mbtilesBounds(value);
            } else if ((value == QStringLiteral("pbf")) || (value == QStringLiteral("mvt"))) {
                result.errorString = "The file has vector tiles, which cannot be shown";
                return result;
            }
        }
    }
    quint64 tileCount = 0;
    if (source.exec(QStringLiteral("SELECT COUNT(*) FROM tiles")) && source.next()) {
        tileCount = source.value(0).toULongLong();
    }

    // One transaction, so that whatever fails leaves the cache as it was, the sets to replace included
    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        result.errorString = "Failed to start transaction for import set";
        return result;
    }
    QSqlQuery query(_database());
    const auto fail = [&result](const QSqlQuery& failed) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to import MBTiles:" << failed.lastError().text();
        result.errorString = "Error importing the map tiles of the file";
        return result;
    };
    if (replace) {
        for (const char* const sql : {"DELETE FROM TilesDownload", "DELETE FROM SetTiles", "DELETE FROM Tiles", "DELETE FROM TileSets WHERE defaultSet = 0"}) {
            if (!query.exec(QLatin1String(sql))) {
                return fail(query);
            }
        }
    }
    if (!query.prepare(QStringLiteral("INSERT INTO TileSets(name, typeStr, type, date) VALUES(?, ?, ?, ?)"))) {
        return fail(query);
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    query.addBindValue(_deduplicateSetName(setName));
    query.addBindValue(mapType);
    query.addBindValue(provider->cacheId());
    query.addBindValue(now);
    if (!query.exec()) {
        return fail(query);
    }
    const quint64 setID = query.lastInsertId().toULongLong();
    if (!attribution.isEmpty() && !_saveAttribution(_database(), setID, attribution)) {
        result.errorString = "Error importing the credit of the map";
        return result;
    }

    QSqlQuery insertTile(_database());
    QSqlQuery linkTile(_database());
    if (!insertTile.prepare(kSaveTileSql)) {
        return fail(insertTile);
    }
    if (!linkTile.prepare(QStringLiteral("INSERT OR IGNORE INTO SetTiles(tileID, setID) SELECT tileID, ? FROM Tiles WHERE hash = ?"))) {
        return fail(linkTile);
    }
    // SQLite can store NULL, text and fractional values even in columns declared INTEGER. Whole numbers of another
    // type are fine: a view that computes the rows can give 2.0.
    if (!source.exec(QStringLiteral("SELECT CAST(zoom_level AS INTEGER), CAST(tile_column AS INTEGER), CAST(tile_row AS INTEGER), tile_data FROM tiles "
                                    "WHERE CAST(zoom_level AS INTEGER) = zoom_level AND CAST(tile_column AS INTEGER) = tile_column "
                                    "AND CAST(tile_row AS INTEGER) = tile_row"))) {
        return fail(source);
    }

    const QString suffix = importedMapSuffix(setID);
    int minZoom = QGC_MAX_MAP_ZOOM;
    int maxZoom = -1;
    QGCTileSet deepest;  // the columns and rows of the tiles of maxZoom
    quint64 tilesRead = 0;
    int lastProgress = -1;
    while (source.next()) {
        tilesRead++;
        const int progress = static_cast<int>((std::min(tilesRead, tileCount) * 100) / std::max<quint64>(tileCount, 1));
        if (progressCb && (progress != lastProgress)) {
            lastProgress = progress;
            progressCb(progress);
        }

        // Checked at their full size: a large number cut to an int can pass for a valid one
        const qint64 fileZoom = source.value(0).toLongLong();
        const qint64 fileColumn = source.value(1).toLongLong();
        const qint64 fileRow = source.value(2).toLongLong();
        const qint64 tilesAcross = ((fileZoom >= 0) && (fileZoom <= QGC_MAX_MAP_ZOOM)) ? (qint64(1) << fileZoom) : 0;
        if ((fileColumn < 0) || (fileColumn >= tilesAcross) || (fileRow < 0) || (fileRow >= tilesAcross)) {
            continue;
        }
        const int zoom = static_cast<int>(fileZoom);
        const int x = static_cast<int>(fileColumn);
        const int y = static_cast<int>(tilesAcross - 1 - fileRow);  // MBTiles counts the rows from the south
        const QByteArray image = source.value(3).toByteArray();
        const QString format = provider->getImageFormat(image);
        if (format.isEmpty() || QImage::fromData(image).isNull()) {
            continue;
        }

        const QString hash = UrlFactory::getTileHash(mapType, x, y, zoom, suffix);
        insertTile.bindValue(0, hash);
        insertTile.bindValue(1, format);
        insertTile.bindValue(2, image);
        insertTile.bindValue(3, image.size());
        insertTile.bindValue(4, provider->cacheId());
        insertTile.bindValue(5, now);
        if (!insertTile.exec()) {
            return fail(insertTile);
        }
        linkTile.bindValue(0, setID);
        linkTile.bindValue(1, hash);
        if (!linkTile.exec()) {
            return fail(linkTile);
        }

        minZoom = std::min(minZoom, zoom);
        if (zoom > maxZoom) {
            maxZoom = zoom;
            deepest.tileX0 = deepest.tileX1 = x;
            deepest.tileY0 = deepest.tileY1 = y;
        } else if (zoom == maxZoom) {
            deepest.tileX0 = std::min(deepest.tileX0, x);
            deepest.tileX1 = std::max(deepest.tileX1, x);
            deepest.tileY0 = std::min(deepest.tileY0, y);
            deepest.tileY1 = std::max(deepest.tileY1, y);
        }
    }
    if (source.lastError().isValid()) {
        return fail(source);  // the tiles read so far are not the whole map
    }
    if (maxZoom < 0) {
        result.errorString = "The file has no map tiles that can be shown";
        return result;
    }

    if (!area) {
        area = TileArea{.west = provider->tileX2long(deepest.tileX0, maxZoom),
                        .south = provider->tileY2lat(deepest.tileY1 + 1, maxZoom),
                        .east = provider->tileX2long(deepest.tileX1 + 1, maxZoom),
                        .north = provider->tileY2lat(deepest.tileY0, maxZoom)};
    }
    if (!query.prepare(QStringLiteral("UPDATE TileSets SET topleftLat = ?, topleftLon = ?, bottomRightLat = ?, bottomRightLon = ?, minZoom = ?, maxZoom = ?, "
                                      "numTiles = (SELECT COUNT(*) FROM SetTiles S WHERE S.setID = TileSets.setID) WHERE setID = ?"))) {
        return fail(query);
    }
    query.addBindValue(area->north);
    query.addBindValue(area->west);
    query.addBindValue(area->south);
    query.addBindValue(area->east);
    query.addBindValue(minZoom);
    query.addBindValue(maxZoom);
    query.addBindValue(setID);
    if (!query.exec()) {
        return fail(query);
    }

    if (!txn.commit()) {
        result.errorString = "Failed to save the imported map tiles";
        return result;
    }
    result.importedTypes.insert(provider->cacheId());
    result.success = true;
    return result;
}

QStringList QGCTileCacheDatabase::importedAttributions()
{
    QStringList attributions;
    if (!_ensureConnected()) {
        return attributions;
    }
    QSqlQuery query(_database());
    if (!query.exec(QStringLiteral("SELECT DISTINCT attribution FROM TileSetAttributions ORDER BY attribution"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to read the credits of the imported maps:" << query.lastError().text();
    }
    while (query.next()) {
        attributions.append(query.value(0).toString());
    }
    return attributions;
}

void QGCTileCacheDatabase::_copyAttribution(const QSqlDatabase& srcDB, quint64 srcSetID, const QSqlDatabase& dstDB, quint64 dstSetID)
{
    QSqlQuery query(srcDB);
    if (!query.prepare(QStringLiteral("SELECT attribution FROM TileSetAttributions WHERE setID = ?"))) {
        return;
    }
    query.addBindValue(srcSetID);
    if (query.exec() && query.next()) {
        (void) _saveAttribution(dstDB, dstSetID, query.value(0).toString());
    }
}

bool QGCTileCacheDatabase::_saveAttribution(const QSqlDatabase& db, quint64 setID, const QString& attribution)
{
    QSqlQuery query(db);
    if (query.prepare(QStringLiteral("INSERT INTO TileSetAttributions(setID, attribution) VALUES(?, ?)"))) {
        query.addBindValue(setID);
        query.addBindValue(attribution);
        if (query.exec()) {
            return true;
        }
    }
    qCWarning(QGCTileCacheDatabaseLog) << "Failed to save the credit of a tile set:" << query.lastError().text();
    return false;
}

DatabaseResult QGCTileCacheDatabase::exportSets(const QList<TileSetRecord>& sets, const QString& path, ProgressCallback progressCb)
{
    DatabaseResult result;
    if (!_ensureConnected()) {
        result.errorString = "Database not connected";
        return result;
    }
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(_databasePath).canonicalFilePath()) {
        result.errorString = "Export path must differ from the active database";
        return result;
    }

    (void) QFile::remove(path);
    QGCSqlHelper::ScopedConnection exportDB(path, /*readOnly=*/false, QStringLiteral("QGeoTileExportSession"));
    if (!exportDB.isValid()) {
        qCCritical(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create export database):" << exportDB.database().lastError();
        result.errorString = "Error opening export database";
        return result;
    }

    if (!_createDB(exportDB.database(), false)) {
        result.errorString = "Error creating export database";
        return result;
    }

    quint64 tileCount = 0;
    quint64 currentCount = 0;
    int lastProgress = -1;
    for (const auto& set : sets) {
        QSqlQuery countQuery(_database());
        quint64 actualCount = 0;
        if (countQuery.prepare("SELECT COUNT(*) FROM Tiles T INNER JOIN SetTiles S ON T.tileID = S.tileID WHERE S.setID = ?")) {
            countQuery.addBindValue(set.setID);
            if (countQuery.exec() && countQuery.next()) {
                actualCount = countQuery.value(0).toULongLong();
            }
        }
        tileCount += (actualCount > 0) ? actualCount : set.numTiles;
    }

    if (tileCount == 0) {
        tileCount = 1;
    }

    for (const auto& set : sets) {
        QSqlQuery query(_database());
        query.setForwardOnly(true);
        if (!query.prepare("SELECT T.hash, T.format, T.tile, T.type, T.date FROM Tiles T "
                           "INNER JOIN SetTiles S ON T.tileID = S.tileID WHERE S.setID = ?")) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare tile query for export set" << set.name;
            continue;
        }
        query.addBindValue(set.setID);
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to query tiles for export set" << set.name;
            continue;
        }

        QGCSqlHelper::Transaction txn(exportDB.database());
        if (!txn.ok()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for export set" << set.name;
            result.errorString = "Failed to start export transaction";
            break;
        }

        QSqlQuery exportQuery(exportDB.database());
        // Preserve the set IDs embedded in imported tile hashes, even for a subset of the maps.
        if (!exportQuery.prepare("INSERT INTO TileSets("
                                 "setID, name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, numTiles, defaultSet, date"
                                 ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")) {
            result.errorString = "Error preparing tile set insert for export";
            break;
        }
        exportQuery.addBindValue(set.setID);
        exportQuery.addBindValue(set.name);
        exportQuery.addBindValue(set.mapTypeStr);
        exportQuery.addBindValue(set.topleftLat);
        exportQuery.addBindValue(set.topleftLon);
        exportQuery.addBindValue(set.bottomRightLat);
        exportQuery.addBindValue(set.bottomRightLon);
        exportQuery.addBindValue(set.minZoom);
        exportQuery.addBindValue(set.maxZoom);
        exportQuery.addBindValue(set.type);
        exportQuery.addBindValue(set.numTiles);
        exportQuery.addBindValue(set.defaultSet);
        exportQuery.addBindValue(set.date);
        if (!exportQuery.exec()) {
            result.errorString = "Error adding tile set to exported database";
            break;
        }

        const quint64 exportSetID = exportQuery.lastInsertId().toULongLong();
        _copyAttribution(_database(), set.setID, exportDB.database(), exportSetID);
        if (!copyMissingTiles(_database(), set.setID, exportDB.database(), exportSetID)) {
            result.errorString = "Error exporting missing tile locations";
            break;
        }

        quint64 skippedTiles = 0;
        while (query.next()) {
            const QString hash = query.value(0).toString();
            const QString format = query.value(1).toString();
            const QByteArray img = query.value(2).toByteArray();
            const int tileType = query.value(3).toInt();
            const quint64 tileDate = query.value(4).toULongLong();

            quint64 exportTileID = 0;
            if (!exportQuery.prepare("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?)")) {
                qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare tile INSERT for export:" << exportQuery.lastError().text();
                skippedTiles++;
                continue;
            }
            exportQuery.addBindValue(hash);
            exportQuery.addBindValue(format);
            exportQuery.addBindValue(img);
            exportQuery.addBindValue(img.size());
            exportQuery.addBindValue(tileType);
            exportQuery.addBindValue(tileDate);
            if (exportQuery.exec()) {
                exportTileID = exportQuery.lastInsertId().toULongLong();
            } else {
                QSqlQuery lookup(exportDB.database());
                if (lookup.prepare("SELECT tileID FROM Tiles WHERE hash = ?")) {
                    lookup.addBindValue(hash);
                    if (lookup.exec() && lookup.next()) {
                        exportTileID = lookup.value(0).toULongLong();
                    }
                }
            }

            if (exportTileID > 0) {
                if (exportQuery.prepare("INSERT OR IGNORE INTO SetTiles(tileID, setID) VALUES(?, ?)")) {
                    exportQuery.addBindValue(exportTileID);
                    exportQuery.addBindValue(exportSetID);
                    if (!exportQuery.exec()) {
                        qCWarning(QGCTileCacheDatabaseLog) << "Failed to link tile to set in export:" << exportQuery.lastError().text();
                    }
                }
            } else {
                skippedTiles++;
            }
            currentCount++;
            if (progressCb) {
                const int progress = qMin(100, static_cast<int>((static_cast<double>(currentCount) / static_cast<double>(tileCount)) * 100.0));
                if (lastProgress != progress) {
                    lastProgress = progress;
                    progressCb(progress);
                }
            }
        }
        if (skippedTiles > 0) {
            qCWarning(QGCTileCacheDatabaseLog) << "Skipped" << skippedTiles << "tiles during export of" << set.name;
        }
        if (!txn.commit()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit export transaction for" << set.name;
        }
    }

    _exportDataVersions(exportDB.database());

    result.success = result.errorString.isEmpty();
    return result;
}

bool QGCTileCacheDatabase::_createDB(QSqlDatabase db, bool createDefault)
{
    // applySqlitePragmas (in connectDB / ScopedConnection ctor) already
    // enabled foreign_keys; nothing to redo here.
    QSqlQuery query(db);

    if (!query.exec("CREATE TABLE IF NOT EXISTS Tiles ("
                    "tileID INTEGER PRIMARY KEY NOT NULL, "
                    "hash TEXT NOT NULL UNIQUE, "
                    "format TEXT NOT NULL, "
                    "tile BLOB NULL, "
                    "size INTEGER, "
                    "type INTEGER, "
                    "date INTEGER DEFAULT 0)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create Tiles db):" << query.lastError().text();
        return false;
    }

    if (!query.exec(
            "CREATE TABLE IF NOT EXISTS TileSets ("
            "setID INTEGER PRIMARY KEY NOT NULL, "
            "name TEXT NOT NULL UNIQUE, "
            "typeStr TEXT, "
            "topleftLat REAL DEFAULT 0.0, "
            "topleftLon REAL DEFAULT 0.0, "
            "bottomRightLat REAL DEFAULT 0.0, "
            "bottomRightLon REAL DEFAULT 0.0, "
            "minZoom INTEGER DEFAULT 3, "
            "maxZoom INTEGER DEFAULT 3, "
            "type INTEGER DEFAULT -1, "
            "numTiles INTEGER DEFAULT 0, "
            "defaultSet INTEGER DEFAULT 0, "
            "date INTEGER DEFAULT 0)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create TileSets db):" << query.lastError().text();
        return false;
    }

    if (!query.exec("CREATE TABLE IF NOT EXISTS SetTiles ("
                    "setID INTEGER NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
                    "tileID INTEGER NOT NULL REFERENCES Tiles(tileID) ON DELETE CASCADE)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create SetTiles db):" << query.lastError().text();
        return false;
    }

    if (!query.exec("CREATE TABLE IF NOT EXISTS TilesDownload ("
                    "setID INTEGER NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
                    "hash TEXT NOT NULL, "
                    "type INTEGER, "
                    "x INTEGER, "
                    "y INTEGER, "
                    "z INTEGER, "
                    "state INTEGER DEFAULT 0)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create TilesDownload db):" << query.lastError().text();
        return false;
    }

    // Added on open to existing caches. Deleting the last set with this gap makes the map try the server again.
    if (!query.exec("CREATE TABLE IF NOT EXISTS MissingTiles ("
                    "setID INTEGER NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
                    "hash TEXT NOT NULL, PRIMARY KEY(setID, hash)) WITHOUT ROWID")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create MissingTiles db):" << query.lastError().text();
    }

    // The data version a provider's cached tiles belong to, kept with the tiles so that the two
    // cannot disagree. Created on every open: caches from before this table get it added.
    // Not a reason to fail: a failed init deletes the cache with everything in it, and on a cache
    // from before this table, creating it can fail where the tables above already exist. Without
    // the table updateDataVersion fails and keeps the tiles.
    if (!query.exec("CREATE TABLE IF NOT EXISTS DataVersions ("
                    "provider TEXT PRIMARY KEY NOT NULL, "
                    "version TEXT NOT NULL)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create DataVersions db):" << query.lastError().text();
    }

    // The credits of imported maps. A table of its own, as caches from before it get it added on opening
    if (!query.exec("CREATE TABLE IF NOT EXISTS TileSetAttributions ("
                    "setID INTEGER PRIMARY KEY NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
                    "attribution TEXT NOT NULL)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create TileSetAttributions db):" << query.lastError().text();
    }

    static const char* indexStatements[] = {
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_settiles_unique ON SetTiles(tileID, setID)",
        "CREATE INDEX IF NOT EXISTS idx_settiles_setid ON SetTiles(setID)",
        "CREATE INDEX IF NOT EXISTS idx_settiles_tileid ON SetTiles(tileID)",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_tilesdownload_setid_hash ON TilesDownload(setID, hash)",
        "CREATE INDEX IF NOT EXISTS idx_tilesdownload_setid_state ON TilesDownload(setID, state)",
        "CREATE INDEX IF NOT EXISTS idx_missingtiles_hash ON MissingTiles(hash)",
        "CREATE INDEX IF NOT EXISTS idx_tiles_date ON Tiles(date)",
        "CREATE INDEX IF NOT EXISTS idx_tiles_type ON Tiles(type)",
    };
    for (const char* sql : indexStatements) {
        if (!query.exec(QLatin1String(sql))) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to create index:" << sql << query.lastError().text();
        }
    }

    if (!QGCSqlHelper::setUserVersion(db, kSchemaVersion)) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to set schema version";
    }

    if (!createDefault) {
        return true;
    }

    if (!query.prepare("SELECT name FROM TileSets WHERE name = ?")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare default set check):" << db.lastError();
        return false;
    }
    query.addBindValue(QStringLiteral("Default Tile Set"));
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (Looking for default tile set):" << db.lastError();
        return true;
    }
    if (query.next()) {
        return true;
    }

    if (!query.prepare("INSERT INTO TileSets(name, defaultSet, date) VALUES(?, ?, ?)")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (prepare default tile set):" << db.lastError();
        return false;
    }
    query.addBindValue(QStringLiteral("Default Tile Set"));
    query.addBindValue(1);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (Creating default tile set):" << db.lastError();
        return false;
    }

    return true;
}

quint64 QGCTileCacheDatabase::_getDefaultTileSet()
{
    if (_defaultSet != kInvalidTileSet) {
        return _defaultSet;
    }

    if (!_ensureConnected()) {
        return kInvalidTileSet;
    }

    QSqlQuery query(_database());
    if (query.exec("SELECT setID FROM TileSets WHERE defaultSet = 1") && query.next()) {
        _defaultSet = query.value(0).toULongLong();
        return _defaultSet;
    }

    qCWarning(QGCTileCacheDatabaseLog) << "Default tile set not found in database";
    return kInvalidTileSet;
}

QHash<int, QString> QGCTileCacheDatabase::_recordedDataVersions(QSqlDatabase db)
{
    QHash<int, QString> versions;
    QSqlQuery query(db);
    // A cache from before data versions has no such table, and so no version
    if (query.exec(QStringLiteral("SELECT provider, version FROM DataVersions"))) {
        while (query.next()) {
            const int cacheId = UrlFactory::cacheIdFromProviderType(query.value(0).toString());
            if (cacheId >= 0) {
                versions.insert(cacheId, query.value(1).toString());
            }
        }
    }
    return versions;
}

QSet<int> QGCTileCacheDatabase::_typesNotToImport(QSqlDatabase importDB, const QHash<int, QString>& ownVersions)
{
    const QHash<int, QString> imported = _recordedDataVersions(importDB);

    QSet<int> types(UrlFactory::kRetiredCacheIds.begin(), UrlFactory::kRetiredCacheIds.end());
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const int cacheId = provider->cacheId();
        if (provider->hasDataVersion() && (!ownVersions.contains(cacheId) || !imported.contains(cacheId) || (imported.value(cacheId) != ownVersions.value(cacheId)))) {
            types.insert(cacheId);
        }
    }
    return types;
}

bool QGCTileCacheDatabase::_filterReplacement(const QHash<int, QString>& ownVersions, DatabaseResult& result)
{
    const QSet<int> skippedTypes = _typesNotToImport(_database(), ownVersions);
    for (const int cacheId : skippedTypes) {
        QList<DeletedTileSet> deletedSets;
        const std::optional<quint64> deletedCount = _deleteTilesAndTheirTileSets(cacheId, &deletedSets);
        if (!deletedCount) {
            return false;
        }
        result.tilesLeftOut += *deletedCount;
        for (const DeletedTileSet& set : std::as_const(deletedSets)) {
            result.setsLeftOut.append(set.name);
        }
    }

    QSqlQuery query(_database());
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const int cacheId = provider->cacheId();
        if (!skippedTypes.contains(cacheId)) {
            continue;
        }
        const bool ownKnown = ownVersions.contains(cacheId);
        // The import's version goes with its tiles: this cache records what it knew of the published
        // version, so that terrain downloaded from here on is not taken for the import's
        const bool restored = ownKnown ? query.prepare(QStringLiteral("INSERT OR REPLACE INTO DataVersions(provider, version) VALUES(?, ?)"))
                                       : query.prepare(QStringLiteral("DELETE FROM DataVersions WHERE provider = ?"));
        if (!restored) {
            return false;
        }
        query.addBindValue(provider->getMapName());
        if (ownKnown) {
            query.addBindValue(ownVersions.value(cacheId));
        }
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to restore the data version:" << query.lastError().text();
            return false;
        }
    }
    return true;
}

std::optional<quint64> QGCTileCacheDatabase::_deleteTilesAndTheirTileSets(int cacheId, QList<DeletedTileSet>* deletedSets)
{
    QSqlQuery query(_database());

    // A set of the provider holds its tiles only
    if (!query.prepare(QStringLiteral("SELECT setID, name FROM TileSets WHERE defaultSet = 0 AND type = ? ORDER BY name"))) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare finding the tile sets of outdated tiles:" << query.lastError().text();
        return std::nullopt;
    }
    query.addBindValue(cacheId);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to find the tile sets of outdated tiles:" << query.lastError().text();
        return std::nullopt;
    }
    QList<DeletedTileSet> sets;
    while (query.next()) {
        sets.append(DeletedTileSet{.setID = query.value(0).toULongLong(), .name = query.value(1).toString()});
    }

    // Their download queues and their links to the tiles go with them
    if (!query.prepare(QStringLiteral("DELETE FROM TileSets WHERE defaultSet = 0 AND type = ?"))) {
        return std::nullopt;
    }
    query.addBindValue(cacheId);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete the tile sets of outdated tiles:" << query.lastError().text();
        return std::nullopt;
    }

    if (!query.prepare(QStringLiteral("DELETE FROM Tiles WHERE type = ?"))) {
        return std::nullopt;
    }
    query.addBindValue(cacheId);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete outdated tiles:" << query.lastError().text();
        return std::nullopt;
    }

    if (deletedSets) {
        *deletedSets = sets;
    }
    return static_cast<quint64>(qMax(0, query.numRowsAffected()));
}

void QGCTileCacheDatabase::_exportDataVersions(QSqlDatabase exportDB)
{
    const QHash<int, QString> ownVersions = _recordedDataVersions(_database());

    QSqlQuery query(exportDB);
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const int cacheId = provider->cacheId();
        if (!provider->hasDataVersion() || !ownVersions.contains(cacheId)) {
            continue;
        }
        // A file that holds no such tiles has no version to record
        if (!query.prepare(QStringLiteral("SELECT 1 FROM Tiles WHERE type = ? LIMIT 1"))) {
            continue;
        }
        query.addBindValue(cacheId);
        if (!query.exec() || !query.next()) {
            continue;
        }

        // Without the version, an import leaves these tiles out
        if (!query.prepare(QStringLiteral("INSERT OR REPLACE INTO DataVersions(provider, version) VALUES(?, ?)"))) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to prepare export of a data version:" << query.lastError().text();
            continue;
        }
        query.addBindValue(provider->getMapName());
        query.addBindValue(ownVersions.value(cacheId));
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to export a data version:" << query.lastError().text();
        }
    }
}

bool QGCTileCacheDatabase::_deleteTilesByIDs(const QList<quint64>& ids)
{
    if (ids.isEmpty()) {
        return true;
    }

    QSqlQuery query(_database());
    if (!query.prepare(QStringLiteral("DELETE FROM Tiles WHERE tileID IN (%1)").arg(QGCSqlHelper::placeholders(static_cast<int>(ids.size()))))) {
        return false;
    }
    for (const quint64 id : ids) {
        query.addBindValue(id);
    }
    return query.exec();
}

QString QGCTileCacheDatabase::_deduplicateSetName(const QString& name)
{
    if (!findTileSetID(name).has_value()) {
        return name;
    }

    QSet<QString> existing;
    existing.insert(name);
    QSqlQuery query(_database());
    QString escaped = name;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    escaped.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    if (query.prepare(QStringLiteral("SELECT name FROM TileSets WHERE name LIKE ? || ' %' ESCAPE '\\'"))) {
        query.addBindValue(escaped);
        if (query.exec()) {
            while (query.next()) {
                existing.insert(query.value(0).toString());
            }
        }
    }

    for (int i = 1; i <= 9999; i++) {
        const QString candidate = QStringLiteral("%1 %2").arg(name).arg(i, 4, 10, QChar('0'));
        if (!existing.contains(candidate)) {
            return candidate;
        }
    }

    return QStringLiteral("%1 %2").arg(name, QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
}

quint64 QGCTileCacheDatabase::_copyTilesForSet(QSqlDatabase srcDB, quint64 srcSetID, quint64 dstSetID, quint64& currentCount, quint64 tileCount, int& lastProgress,
                                               ProgressCallback progressCb, quint64* tilesIteratedOut, const QSet<int>& skippedTypes, bool useTransaction)
{
    QSqlQuery subQuery(srcDB);
    subQuery.setForwardOnly(true);
    if (!subQuery.prepare("SELECT T.hash, T.format, T.tile, T.type, T.date FROM Tiles T "
                          "INNER JOIN SetTiles S ON T.tileID = S.tileID WHERE S.setID = ?")) {
        if (tilesIteratedOut) {
            *tilesIteratedOut = 0;
        }
        return 0;
    }
    subQuery.addBindValue(srcSetID);
    if (!subQuery.exec()) {
        if (tilesIteratedOut) {
            *tilesIteratedOut = 0;
        }
        return 0;
    }

    quint64 tilesFound = 0;
    quint64 tilesLinked = 0;

    std::unique_ptr<QGCSqlHelper::Transaction> txn;
    if (useTransaction) {
        txn = std::make_unique<QGCSqlHelper::Transaction>(_database());
        if (!txn->ok()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for merge import";
            if (tilesIteratedOut) {
                *tilesIteratedOut = 0;
            }
            return 0;
        }
    }

    const QString suffix = importedMapSuffix(dstSetID);
    QSqlQuery cQuery(_database());
    while (subQuery.next()) {
        const int tileType = subQuery.value(3).toInt();
        if (skippedTypes.contains(tileType)) {
            continue;
        }
        tilesFound++;
        QString hash = subQuery.value(0).toString();
        const QString format = subQuery.value(1).toString();
        const QByteArray img = subQuery.value(2).toByteArray();
        const quint64 tileDate = subQuery.value(4).toULongLong();
        if (tileType == importedMapCacheId()) {
            hash = hash.left(UrlFactory::kHashLengthWithoutSource) + suffix;
        }

        quint64 importTileID = 0;
        if (cQuery.prepare("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?)")) {
            cQuery.addBindValue(hash);
            cQuery.addBindValue(format);
            cQuery.addBindValue(img);
            cQuery.addBindValue(img.size());
            cQuery.addBindValue(tileType);
            cQuery.addBindValue(tileDate);
            if (cQuery.exec()) {
                importTileID = cQuery.lastInsertId().toULongLong();
            } else {
                if (cQuery.prepare("SELECT tileID FROM Tiles WHERE hash = ?")) {
                    cQuery.addBindValue(hash);
                    if (cQuery.exec() && cQuery.next()) {
                        importTileID = cQuery.value(0).toULongLong();
                    }
                }
            }
        }

        if (importTileID > 0) {
            if (cQuery.prepare("INSERT OR IGNORE INTO SetTiles(tileID, setID) VALUES(?, ?)")) {
                cQuery.addBindValue(importTileID);
                cQuery.addBindValue(dstSetID);
                if (cQuery.exec() && cQuery.numRowsAffected() > 0) {
                    tilesLinked++;
                }
            }
        }

        currentCount++;
        if (tileCount > 0 && progressCb) {
            const int progress = qMin(100, static_cast<int>((static_cast<double>(currentCount) / static_cast<double>(tileCount)) * 100.0));
            if (lastProgress != progress) {
                lastProgress = progress;
                progressCb(progress);
            }
        }
    }

    if (txn && !txn->commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit merge import transaction";
        if (tilesIteratedOut) {
            *tilesIteratedOut = tilesFound;
        }
        return 0;
    }

    if (tilesIteratedOut) {
        *tilesIteratedOut = tilesFound;
    }
    return tilesLinked;
}
