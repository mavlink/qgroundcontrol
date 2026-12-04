#include "QGCTileCacheDatabase.h"

#include <algorithm>
#include <atomic>
#include <iterator>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "MapProvider.h"
#include "QGCCacheTile.h"
#include "QGCLoggingCategory.h"
#include "QGCMapUrlEngine.h"
#include "QGCSqlHelper.h"
#include "QGCTile.h"
#include "QGCTileSet.h"
#include "QGCWorkDirectory.h"

QGC_LOGGING_CATEGORY(QGCTileCacheDatabaseLog, "QtLocationPlugin.QGCTileCacheDatabase")

static std::atomic<quint64> s_connectionCounter{0};

namespace {

/// Where a replace import sets the cache aside until the import has opened as the new cache
QString tileCacheBackupPath(const QString& databasePath)
{
    return databasePath + QStringLiteral(".bak");
}

/// Suffixes of a database and of the files SQLite keeps beside it: the write-ahead log, its index and the rollback
/// journal. Those belong to the database of their name: one left beside another database would be applied to it
QStringList tileDatabaseFileSuffixes()
{
    return {QString(), QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal")};
}

/// Let the owner write a file of the cache. A file QGC did not make may forbid it (a file from a CD or one marked
/// read-only keeps that through a copy or a move): SQLite then opens it read-only without a word, and Windows
/// refuses to remove a file with the read-only attribute
void makeTileDatabaseFileWritable(const QString& path)
{
    if (QFile::exists(path)) {
        (void) QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

/// Rename a database with the files SQLite keeps beside it. If one cannot be renamed, those already renamed are put
/// back
bool renameTileDatabaseFiles(const QString& from, const QString& to)
{
    QStringList renamed;
    for (const QString& suffix : tileDatabaseFileSuffixes()) {
        if (!QFile::exists(from + suffix)) {
            continue;
        }
        makeTileDatabaseFileWritable(from + suffix);
        if (!QFile::rename(from + suffix, to + suffix)) {
            for (const QString& done : std::as_const(renamed)) {
                (void) QFile::rename(to + done, from + done);
            }
            return false;
        }
        renamed.append(suffix);
    }
    return true;
}

void removeTileDatabaseFiles(const QString& path)
{
    for (const QString& suffix : tileDatabaseFileSuffixes()) {
        makeTileDatabaseFileWritable(path + suffix);
        (void) QFile::remove(path + suffix);
    }
}

bool anyTileDatabaseFileExists(const QString& path)
{
    const QStringList suffixes = tileDatabaseFileSuffixes();
    return std::any_of(suffixes.cbegin(), suffixes.cend(),
                       [&path](const QString& suffix) { return QFile::exists(path + suffix); });
}

std::atomic<quint64> s_tileSetFileReaderCounter{0};

/// Read-only connection to a tile set file that SQLite reads as it is ("immutable"): it writes nothing beside the
/// file, so a tile set file in WAL mode, as exportSets() writes it, can be read in a folder QGC cannot write to.
/// It does not see what a write-ahead log or a rollback journal beside the file holds: _importRefusal() refuses a
/// file that has one
class TileSetFileReader
{
public:
    explicit TileSetFileReader(const QString& path)
        : _connectionName(QStringLiteral("QGeoTileSetFile_%1").arg(s_tileSetFileReaderCounter.fetch_add(1)))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), _connectionName);
        db.setDatabaseName(QGCTileCacheDatabase::immutableFileUri(QFileInfo(path).absoluteFilePath()));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_OPEN_URI"));
        _valid = db.open();
    }

    ~TileSetFileReader()
    {
        {
            QSqlDatabase db = QSqlDatabase::database(_connectionName, false);
            if (db.isOpen()) {
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(_connectionName);
    }

    TileSetFileReader(const TileSetFileReader&) = delete;
    TileSetFileReader& operator=(const TileSetFileReader&) = delete;

    bool isValid() const { return _valid; }

    QSqlDatabase database() const { return QSqlDatabase::database(_connectionName, false); }

private:
    QString _connectionName;
    bool _valid = false;
};

}  // namespace

QString QGCTileCacheDatabase::immutableFileUri(const QString& absolutePath)
{
    // QUrl::fromLocalFile() takes the server of a UNC path for the authority, which SQLite refuses. Everything but
    // the separators and a drive's colon is encoded, so that no character of a name ends the path or starts a parameter
    const QString path = QString::fromLatin1(QUrl::toPercentEncoding(absolutePath, QByteArrayLiteral("/:")));
    const QString authority = path.startsWith(QLatin1Char('/')) ? QStringLiteral("//") : QStringLiteral("///");
    return QStringLiteral("file:") + authority + path + QStringLiteral("?immutable=1");
}

QGCTileCacheDatabase::QGCTileCacheDatabase(const QString &databasePath)
    : _databasePath(databasePath)
    , _connectionName(QStringLiteral("QGCTileCache_%1").arg(s_connectionCounter.fetch_add(1)))
{
}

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
            query.exec("DROP TABLE IF EXISTS SetTiles");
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
    query.exec("DROP TABLE IF EXISTS SetTiles");
    query.exec("DROP TABLE IF EXISTS Tiles");
    query.exec("DROP TABLE IF EXISTS TileSets");
    query.exec("DROP TABLE IF EXISTS DataVersions");
    return true;
}

bool QGCTileCacheDatabase::init()
{
    _failed = false;
    if (!_databasePath.isEmpty()) {
        qCDebug(QGCTileCacheDatabaseLog) << "Mapping cache directory:" << _databasePath;

        // A replace import that did not end, by a crash or a failed restore, left the cache in the backup. Only
        // where no cache has been made since is it certain that putting it back loses nothing. Otherwise the backup
        // stays, and a replace import refuses to run until the user has dealt with it
        const QString backupPath = tileCacheBackupPath(_databasePath);
        if (!anyTileDatabaseFileExists(_databasePath) && QFile::exists(backupPath)) {
            if (renameTileDatabaseFiles(backupPath, _databasePath)) {
                qCWarning(QGCTileCacheDatabaseLog) << "Put back the tile cache that an import set aside:" << backupPath;
            } else {
                qCWarning(QGCTileCacheDatabaseLog)
                    << "Could not put back the tile cache that an import set aside:" << backupPath;
            }
        }
        // A cache that an earlier import of a read-only file left read-only heals here
        makeTileDatabaseFileWritable(_databasePath);
        // What an archive import that crashed or was killed unpacked can be gigabytes, and goes now rather than at the
        // next archive import. A directory that an import of this or another QGC uses is locked, and stays
        (void) QGCWorkDirectory::removeStale(QFileInfo(_databasePath).absolutePath(), kUnpackDirectoryPrefix);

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
            } else {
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

    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", _connectionName);
        db.setDatabaseName(_databasePath);
        _valid = db.open();
        if (_valid) {
            QGCSqlHelper::applySqlitePragmas(db);
            _connected = true;
        } else {
            qCCritical(QGCTileCacheDatabaseLog) << "Map Cache SQL error (open db):" << db.lastError();
        }
    }
    if (!_valid) {
        // Once no handle of the connection is left: Qt warns about one that is removed while in use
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

bool QGCTileCacheDatabase::saveTile(const QString &hash, const QString &format, const QByteArray &img, const QString &type, quint64 tileSet)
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
    // An upsert: a tile fetched again replaces the stored body, so an entry whose body a consumer
    // rejected (treating it as a cache miss) does not outlive the fetch that corrects it. The
    // tileID is kept, so the SetTiles rows of other sets holding the tile stand.
    if (!query.prepare("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?) "
                       "ON CONFLICT(hash) DO UPDATE SET format = excluded.format, tile = excluded.tile, "
                       "size = excluded.size, type = excluded.type, date = excluded.date")) {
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

    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit saveTile transaction";
        return false;
    }

    qCDebug(QGCTileCacheDatabaseLog) << "HASH:" << hash;
    return true;
}

std::unique_ptr<QGCCacheTile> QGCTileCacheDatabase::getTile(const QString &hash)
{
    if (!_ensureConnected()) {
        return nullptr;
    }

    QSqlQuery query(_database());
    if (!query.prepare("SELECT tile, format, type FROM Tiles WHERE hash = ?")) {
        return nullptr;
    }
    query.addBindValue(hash);
    if (query.exec() && query.next()) {
        const QByteArray tileData = query.value(0).toByteArray();
        const QString format = query.value(1).toString();
        const QString type = UrlFactory::providerTypeFromCacheId(query.value(2).toInt());
        qCDebug(QGCTileCacheDatabaseLog) << "(Found in DB) HASH:" << hash;
        return std::make_unique<QGCCacheTile>(hash, tileData, format, type);
    }

    qCDebug(QGCTileCacheDatabaseLog) << "(NOT in DB) HASH:" << hash;
    return nullptr;
}

std::optional<quint64> QGCTileCacheDatabase::findTile(const QString &hash)
{
    if (!_ensureConnected()) {
        return std::nullopt;
    }

    QSqlQuery query(_database());
    if (!query.prepare("SELECT tileID FROM Tiles WHERE hash = ?")) {
        return std::nullopt;
    }
    query.addBindValue(hash);
    if (query.exec() && query.next()) {
        return query.value(0).toULongLong();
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

std::optional<quint64> QGCTileCacheDatabase::createTileSet(const QString &name, const QString &mapTypeStr,
                                                            double topleftLat, double topleftLon,
                                                            double bottomRightLat, double bottomRightLon,
                                                            int minZoom, int maxZoom, const QString &type, quint32 numTiles)
{
    if (!_ensureConnected()) {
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
    query.addBindValue(UrlFactory::cacheIdFromProviderType(type));
    query.addBindValue(numTiles);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (add tileSet into TileSets):" << query.lastError().text();
        return std::nullopt;
    }

    const quint64 setID = query.lastInsertId().toULongLong();

    // Process tiles in streaming batches to avoid holding all coordinates in memory
    constexpr int kHashBatchSize = 500;
    const int cacheId = UrlFactory::cacheIdFromProviderType(type);

    struct TileCoord { int x, y; QString hash; };

    auto processBatch = [&](const QList<TileCoord> &tiles, int z) -> bool {
        QHash<QString, quint64> existingTiles;
        QSqlQuery lookup(_database());
        lookup.setForwardOnly(true);
        if (lookup.prepare(QStringLiteral("SELECT hash, tileID FROM Tiles WHERE hash IN (%1)").arg(QGCSqlHelper::placeholders(tiles.size())))) {
            for (const auto &tc : tiles) {
                lookup.addBindValue(tc.hash);
            }
            if (lookup.exec()) {
                while (lookup.next()) {
                    existingTiles.insert(lookup.value(0).toString(), lookup.value(1).toULongLong());
                }
            }
        }

        for (const auto &tc : tiles) {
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

        QList<TileCoord> batch;
        batch.reserve(kHashBatchSize);

        for (int x = set.tileX0; x <= set.tileX1; x++) {
            for (int y = set.tileY0; y <= set.tileY1; y++) {
                batch.append({x, y, UrlFactory::getTileHash(type, x, y, z)});

                if (batch.size() >= kHashBatchSize) {
                    if (!processBatch(batch, z)) return std::nullopt;
                    batch.clear();
                }
            }
        }

        if (!batch.isEmpty()) {
            if (!processBatch(batch, z)) return std::nullopt;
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

    // Find tiles unique to this set (not shared with other sets)
    // Must collect IDs before deleting SetTiles links
    QList<quint64> uniqueTileIDs;
    if (query.prepare(QStringLiteral("SELECT tileID FROM SetTiles WHERE tileID IN (%1)").arg(kUniqueTilesSubquery))) {
        query.addBindValue(id);
        if (query.exec()) {
            while (query.next()) {
                uniqueTileIDs.append(query.value(0).toULongLong());
            }
        }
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

    // Delete unique tiles (no longer referenced by any set)
    if (!uniqueTileIDs.isEmpty()) {
        if (query.prepare(QStringLiteral("DELETE FROM Tiles WHERE tileID IN (%1)").arg(QGCSqlHelper::placeholders(uniqueTileIDs.size())))) {
            for (const quint64 tileID : uniqueTileIDs) {
                query.addBindValue(tileID);
            }
            if (!query.exec()) {
                qCWarning(QGCTileCacheDatabaseLog) << "Failed to delete unique tiles:" << query.lastError().text();
                return false;
            }
        }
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

bool QGCTileCacheDatabase::renameTileSet(quint64 setID, const QString &newName)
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

std::optional<quint64> QGCTileCacheDatabase::findTileSetID(const QString &name)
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

bool QGCTileCacheDatabase::resetDatabase()
{
    if (!_ensureConnected()) {
        return false;
    }

    _defaultSet = kInvalidTileSet;

    QGCSqlHelper::Transaction txn(_database());
    if (!txn.ok()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for resetDatabase";
        return false;
    }
    QSqlQuery query(_database());
    // DataVersions stays: tiles downloaded from here on are of the versions it records, and
    // without them the next version check would take those tiles for whatever is published then
    if (!query.exec("DROP TABLE IF EXISTS TilesDownload") || !query.exec("DROP TABLE IF EXISTS SetTiles") ||
        !query.exec("DROP TABLE IF EXISTS Tiles") || !query.exec("DROP TABLE IF EXISTS TileSets")) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to drop tables:" << query.lastError().text();
        return false;
    }
    if (!txn.commit()) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to commit table drops in resetDatabase";
        return false;
    }
    _valid = _createDB(_database());
    return _valid;
}

QList<QGCTile> QGCTileCacheDatabase::getTileDownloadList(quint64 setID, int count)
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
        if (query.prepare(QStringLiteral("UPDATE TilesDownload SET state = ? WHERE setID = ? AND hash IN (%1)").arg(QGCSqlHelper::placeholders(tiles.size())))) {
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

bool QGCTileCacheDatabase::updateTileDownloadState(quint64 setID, int state, const QString &hash)
{
    if (!_ensureConnected()) {
        return false;
    }

    QSqlQuery query(_database());
    if (state == QGCTile::StateComplete) {
        if (!query.prepare("DELETE FROM TilesDownload WHERE setID = ? AND hash = ?")) {
            return false;
        }
        query.addBindValue(setID);
        query.addBindValue(hash);
    } else {
        if (!query.prepare("UPDATE TilesDownload SET state = ? WHERE setID = ? AND hash = ?")) {
            return false;
        }
        query.addBindValue(state);
        query.addBindValue(setID);
        query.addBindValue(hash);
    }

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

std::optional<bool> QGCTileCacheDatabase::updateDataVersion(const QString& type, const QString& version,
                                                            QList<DeletedTileSet>* deletedSets)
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
    if (!query.prepare("SELECT tileID, hash FROM Tiles WHERE LENGTH(tile) = ? AND tile = ?")) {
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

SetTotalsResult QGCTileCacheDatabase::computeSetTotals(quint64 setID, bool isDefault, quint32 totalTileCount, const QString &type)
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

QString QGCTileCacheDatabase::_importRefusal(const QString& path, bool requireCurrentSchema)
{
    const QString fileName = QFileInfo(path).fileName();

    // What a write-ahead log or a hot journal beside the file holds is not in the file: a copy of it, or a read that
    // writes nothing, would miss it
    for (const QString& suffix : {QStringLiteral("-wal"), QStringLiteral("-journal")}) {
        if (QFileInfo(path + suffix).size() > 0) {
            return QCoreApplication::translate("QGCTileCacheDatabase",
                                               "%1 cannot be imported while %2 is beside it: another program has it "
                                               "open, or did not close it")
                .arg(fileName, fileName + suffix);
        }
    }

    TileSetFileReader importDB(path);
    if (!importDB.isValid()) {
        return QCoreApplication::translate("QGCTileCacheDatabase", "%1 cannot be opened: %2")
            .arg(fileName, importDB.database().lastError().text());
    }

    // Opening does not read the file: the first query fails for a file that is no SQLite database
    QSqlDatabase db = importDB.database();
    const std::optional<int> version = QGCSqlHelper::userVersion(db);
    static const char* const tableChecks[] = {
        "SELECT tileID, hash, format, tile, size, type, date FROM Tiles LIMIT 0",
        // In parentheses: clang takes two adjacent literals in a list for a missing comma
        ("SELECT setID, name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, "
         "numTiles, defaultSet, date FROM TileSets LIMIT 0"),
        "SELECT setID, tileID FROM SetTiles LIMIT 0",
    };
    QSqlQuery query(db);
    const bool hasTables = version && std::all_of(std::begin(tableChecks), std::end(tableChecks),
                                                  [&query](const char* sql) { return query.exec(QLatin1String(sql)); });
    if (!hasTables) {
        return QCoreApplication::translate("QGCTileCacheDatabase", "%1 is not a tile set file of QGroundControl")
            .arg(fileName);
    }

    // init() would discard the tiles of another schema version
    if (requireCurrentSchema && (*version != kSchemaVersion)) {
        return QCoreApplication::translate("QGCTileCacheDatabase",
                                           "%1 holds tile sets in the format of another version of QGroundControl, "
                                           "which cannot replace the tile cache")
            .arg(fileName);
    }

    return {};
}

QString QGCTileCacheDatabase::_restoreAfterFailedImport(const QString& backupPath, bool hasBackup,
                                                        const QHash<int, QString>& ownDataVersions)
{
    disconnectDB();
    removeTileDatabaseFiles(_databasePath);
    const bool restored = !hasBackup || renameTileDatabaseFiles(backupPath, _databasePath);
    const bool opened = init() && connectDB();
    if (!restored) {
        qCWarning(QGCTileCacheDatabaseLog) << "Could not put the tile cache back from" << backupPath;
        // A cache made anew in its place records the versions the old one did: without them, terrain saved
        // from here on would pass for whichever version the next session finds
        if (opened && !_restoreDataVersions(ownDataVersions)) {
            _valid = false;
            _failed = true;
            disconnectDB();
            removeTileDatabaseFiles(_databasePath);
        }
        return QCoreApplication::translate("QGCTileCacheDatabase", "The tile cache could not be put back: it is in %1")
            .arg(backupPath);
    }
    return QCoreApplication::translate("QGCTileCacheDatabase", "The tile cache is unchanged");
}

DatabaseResult QGCTileCacheDatabase::importSetsReplace(const QString& path, ProgressCallback progressCb, bool movable)
{
    DatabaseResult result;
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(_databasePath).canonicalFilePath()) {
        result.errorString = "Import path must differ from the active database";
        return result;
    }

    // A backup that is left is the only copy of the tiles of an import that did not end
    const QString backupPath = tileCacheBackupPath(_databasePath);
    if (anyTileDatabaseFileExists(backupPath)) {
        result.errorString = QCoreApplication::translate("QGCTileCacheDatabase",
                                                         "An earlier import that did not end left the tile cache in "
                                                         "%1: close QGroundControl, then put that file in place of %2 "
                                                         "or move it away, and import again")
                                 .arg(backupPath, _databasePath);
        return result;
    }

    // init() takes any SQLite file for the cache and adds the tables it lacks: what is not a tile set file must
    // never get there
    result.errorString = _importRefusal(path, /*requireCurrentSchema=*/true);
    if (!result.errorString.isEmpty()) {
        return result;
    }

    const QString fileName = QFileInfo(path).fileName();
    const QHash<int, QString> ownDataVersions = _recordedDataVersions(_database());
    _defaultSet = kInvalidTileSet;
    disconnectDB();

    // The cache is set aside, and kept until the import has opened as the new cache
    const bool hasBackup = QFile::exists(_databasePath);
    if (hasBackup && !renameTileDatabaseFiles(_databasePath, backupPath)) {
        if (init()) {
            (void) connectDB();
        }
        result.errorString =
            QCoreApplication::translate(
                "QGCTileCacheDatabase",
                "The tile cache could not be set aside for the import of %1. The tile cache is unchanged")
                .arg(fileName);
        return result;
    }
    if (progressCb) {
        progressCb(10);
    }

    // A copy is made under a name of its own and renamed into place: a crash then leaves the cache either missing or
    // complete, never a part of it where init() would take it for the cache
    const auto putImportInPlace = [this, &path, movable]() {
        if (movable && QFile::rename(path, _databasePath)) {
            makeTileDatabaseFileWritable(_databasePath);
            return true;
        }
        const QString copyPath = _databasePath + QStringLiteral(".import");
        removeTileDatabaseFiles(copyPath);
        if (QFile::copy(path, copyPath)) {
            makeTileDatabaseFileWritable(copyPath);
            if (QFile::rename(copyPath, _databasePath)) {
                return true;
            }
        }
        removeTileDatabaseFiles(copyPath);
        return false;
    };
    if (!putImportInPlace()) {
        result.errorString =
            QCoreApplication::translate("QGCTileCacheDatabase", "%1 could not be copied into the tile cache. %2")
                .arg(fileName, _restoreAfterFailedImport(backupPath, hasBackup, ownDataVersions));
        return result;
    }
    if (progressCb) {
        progressCb(25);
    }

    // A database that cannot be written opens all the same: a write proves it
    const auto writable = [this]() {
        QSqlDatabase db = _database();
        return QGCSqlHelper::setUserVersion(db, kSchemaVersion);
    };
    if (!_importRefusal(_databasePath, /*requireCurrentSchema=*/true).isEmpty() || !init() || !connectDB() ||
        !writable()) {
        result.errorString =
            QCoreApplication::translate("QGCTileCacheDatabase", "%1 could not be opened as the tile cache. %2")
                .arg(fileName, _restoreAfterFailedImport(backupPath, hasBackup, ownDataVersions));
        return result;
    }

    // Left in place, terrain of unknown version would pass for current at the next version check
    QStringList setsLeftOut;
    const std::optional<quint64> tilesDeleted = _deleteImportedTilesOfOtherDataVersions(ownDataVersions, &setsLeftOut);
    if (!tilesDeleted) {
        result.errorString =
            QCoreApplication::translate(
                "QGCTileCacheDatabase",
                "The tiles of %1 that are not of the data version of this tile cache could not be removed. %2")
                .arg(fileName, _restoreAfterFailedImport(backupPath, hasBackup, ownDataVersions));
        return result;
    }
    result.tilesLeftOut = *tilesDeleted;
    result.setsLeftOut = setsLeftOut;
    removeTileDatabaseFiles(backupPath);

    if (progressCb) {
        progressCb(100);
    }
    result.success = true;
    return result;
}

DatabaseResult QGCTileCacheDatabase::importSetsMerge(const QString &path, ProgressCallback progressCb)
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
    result.errorString = _importRefusal(path, /*requireCurrentSchema=*/false);
    if (!result.errorString.isEmpty()) {
        return result;
    }

    TileSetFileReader importDB(path);
    if (!importDB.isValid()) {
        result.errorString = "Error opening import database";
        return result;
    }

    QSqlQuery query(importDB.database());
    quint64 tileCount = 0;
    int lastProgress = -1;
    if (query.exec("SELECT COUNT(tileID) FROM Tiles") && query.next()) {
        tileCount = query.value(0).toULongLong();
    }

    bool tilesImported = false;

    const QSet<int> skippedTypes = _typesNotToMerge(importDB.database());
    for (const int skippedType : skippedTypes) {
        bool counted = false;
        if (query.prepare(QStringLiteral("SELECT COUNT(*) FROM Tiles WHERE type = ?"))) {
            query.addBindValue(skippedType);
            if (query.exec() && query.next()) {
                result.tilesLeftOut += query.value(0).toULongLong();
                counted = true;
            }
        }
        if (!counted) {
            // The tiles are left out all the same, and the user is told of fewer than there were
            qCWarning(QGCTileCacheDatabaseLog)
                << "Failed to count the tiles an import leaves out:" << query.lastError().text();
        }
    }

    // Named: such a set may hold no tiles to count, and the file may hold no tiles at all. The
    // sets are left out below, as sets none of whose tiles came in.
    if (query.exec(QStringLiteral("SELECT name, type FROM TileSets WHERE defaultSet = 0 ORDER BY name"))) {
        while (query.next()) {
            if (skippedTypes.contains(query.value(1).toInt())) {
                result.setsLeftOut.append(query.value(0).toString());
            }
        }
    } else {
        qCWarning(QGCTileCacheDatabaseLog)
            << "Failed to find the tile sets an import leaves out:" << query.lastError().text();
    }

    if (tileCount > 0) {
        if (query.exec("SELECT * FROM TileSets ORDER BY defaultSet DESC, name ASC")) {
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
                }

                quint64 tilesIterated = 0;
                const quint64 tilesSaved =
                    _copyTilesForSet(importDB.database(), setID, insertSetID, currentCount, tileCount, lastProgress,
                                     progressCb, &tilesIterated, skippedTypes, false);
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

DatabaseResult QGCTileCacheDatabase::exportSets(const QList<TileSetRecord> &sets, const QString &path, ProgressCallback progressCb)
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
    QGCSqlHelper::ScopedConnection exportDB(path, /*readOnly=*/false,
                                            QStringLiteral("QGeoTileExportSession"));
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
    for (const auto &set : sets) {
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

    for (const auto &set : sets) {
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
        if (!exportQuery.prepare("INSERT INTO TileSets("
            "name, typeStr, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, type, numTiles, defaultSet, date"
            ") VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")) {
            result.errorString = "Error preparing tile set insert for export";
            break;
        }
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

    if (!query.exec(
        "CREATE TABLE IF NOT EXISTS Tiles ("
        "tileID INTEGER PRIMARY KEY NOT NULL, "
        "hash TEXT NOT NULL UNIQUE, "
        "format TEXT NOT NULL, "
        "tile BLOB NULL, "
        "size INTEGER, "
        "type INTEGER, "
        "date INTEGER DEFAULT 0)"))
    {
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
        "date INTEGER DEFAULT 0)"))
    {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create TileSets db):" << query.lastError().text();
        return false;
    }

    if (!query.exec(
        "CREATE TABLE IF NOT EXISTS SetTiles ("
        "setID INTEGER NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
        "tileID INTEGER NOT NULL REFERENCES Tiles(tileID) ON DELETE CASCADE)"))
    {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create SetTiles db):" << query.lastError().text();
        return false;
    }

    if (!query.exec(
        "CREATE TABLE IF NOT EXISTS TilesDownload ("
        "setID INTEGER NOT NULL REFERENCES TileSets(setID) ON DELETE CASCADE, "
        "hash TEXT NOT NULL, "
        "type INTEGER, "
        "x INTEGER, "
        "y INTEGER, "
        "z INTEGER, "
        "state INTEGER DEFAULT 0)"))
    {
        qCWarning(QGCTileCacheDatabaseLog) << "Map Cache SQL error (create TilesDownload db):" << query.lastError().text();
        return false;
    }

    // The data version a provider's cached tiles belong to, kept with the tiles so that the two
    // cannot disagree. Created on every open: caches from before this table get it added.
    // Not a reason to fail: a failed init deletes the cache with everything in it, and on a cache
    // from before this table, creating it can fail where the tables above already exist. Without
    // the table updateDataVersion fails and keeps the tiles.
    if (!query.exec("CREATE TABLE IF NOT EXISTS DataVersions ("
                    "provider TEXT PRIMARY KEY NOT NULL, "
                    "version TEXT NOT NULL)")) {
        qCWarning(QGCTileCacheDatabaseLog)
            << "Map Cache SQL error (create DataVersions db):" << query.lastError().text();
    }

    static const char* indexStatements[] = {
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_settiles_unique ON SetTiles(tileID, setID)",
        "CREATE INDEX IF NOT EXISTS idx_settiles_setid ON SetTiles(setID)",
        "CREATE INDEX IF NOT EXISTS idx_settiles_tileid ON SetTiles(tileID)",
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_tilesdownload_setid_hash ON TilesDownload(setID, hash)",
        "CREATE INDEX IF NOT EXISTS idx_tilesdownload_setid_state ON TilesDownload(setID, state)",
        "CREATE INDEX IF NOT EXISTS idx_tiles_date ON Tiles(date)",
        "CREATE INDEX IF NOT EXISTS idx_tiles_type ON Tiles(type)",
    };
    for (const char *sql : indexStatements) {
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

QSet<int> QGCTileCacheDatabase::_typesNotToMerge(QSqlDatabase importDB)
{
    const QHash<int, QString> imported = _recordedDataVersions(importDB);
    const QHash<int, QString> own = _recordedDataVersions(_database());

    QSet<int> types;
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const int cacheId = provider->cacheId();
        if (provider->hasDataVersion() &&
            (!imported.contains(cacheId) || (imported.value(cacheId) != own.value(cacheId)))) {
            types.insert(cacheId);
        }
    }
    return types;
}

std::optional<quint64> QGCTileCacheDatabase::_deleteImportedTilesOfOtherDataVersions(
    const QHash<int, QString>& ownVersions, QStringList* setsLeftOut)
{
    const QHash<int, QString> imported = _recordedDataVersions(_database());

    quint64 tilesDeleted = 0;
    QSqlQuery query(_database());
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const int cacheId = provider->cacheId();
        if (!provider->hasDataVersion()) {
            continue;
        }
        const bool ownKnown = ownVersions.contains(cacheId);
        if (ownKnown && imported.contains(cacheId) && (imported.value(cacheId) == ownVersions.value(cacheId))) {
            continue;
        }

        QList<DeletedTileSet> deletedSets;
        const std::optional<quint64> deletedCount = _deleteTilesAndTheirTileSets(cacheId, &deletedSets);
        if (!deletedCount) {
            return std::nullopt;
        }
        tilesDeleted += *deletedCount;
        if (setsLeftOut) {
            for (const DeletedTileSet& set : deletedSets) {
                setsLeftOut->append(set.name);
            }
        }

        // The import's version goes with its tiles: this cache records what it knew of the published
        // version, so that terrain downloaded from here on is not taken for the import's
        const bool restored =
            ownKnown
                ? query.prepare(QStringLiteral("INSERT OR REPLACE INTO DataVersions(provider, version) VALUES(?, ?)"))
                : query.prepare(QStringLiteral("DELETE FROM DataVersions WHERE provider = ?"));
        if (!restored) {
            return std::nullopt;
        }
        query.addBindValue(provider->getMapName());
        if (ownKnown) {
            query.addBindValue(ownVersions.value(cacheId));
        }
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to restore the data version:" << query.lastError().text();
            return std::nullopt;
        }
    }
    return tilesDeleted;
}

bool QGCTileCacheDatabase::_restoreDataVersions(const QHash<int, QString>& versions)
{
    QGCSqlHelper::Transaction txn(_database());
    QSqlQuery query(_database());
    bool restored = txn.ok() && query.exec(QStringLiteral("DELETE FROM DataVersions"));
    for (auto it = versions.cbegin(); restored && (it != versions.cend()); ++it) {
        restored = query.prepare(QStringLiteral("INSERT INTO DataVersions(provider, version) VALUES(?, ?)"));
        if (restored) {
            query.addBindValue(UrlFactory::providerTypeFromCacheId(it.key()));
            query.addBindValue(it.value());
            restored = query.exec();
        }
    }
    restored = restored && txn.commit();
    if (!restored) {
        qCWarning(QGCTileCacheDatabaseLog) << "Failed to restore the data versions:" << query.lastError().text();
    }
    return restored;
}

std::optional<quint64> QGCTileCacheDatabase::_deleteTilesAndTheirTileSets(int cacheId,
                                                                          QList<DeletedTileSet>* deletedSets)
{
    QSqlQuery query(_database());

    // A set of the provider holds its tiles only
    if (!query.prepare(
            QStringLiteral("SELECT setID, name FROM TileSets WHERE defaultSet = 0 AND type = ? ORDER BY name"))) {
        qCWarning(QGCTileCacheDatabaseLog)
            << "Failed to prepare finding the tile sets of outdated tiles:" << query.lastError().text();
        return std::nullopt;
    }
    query.addBindValue(cacheId);
    if (!query.exec()) {
        qCWarning(QGCTileCacheDatabaseLog)
            << "Failed to find the tile sets of outdated tiles:" << query.lastError().text();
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
        qCWarning(QGCTileCacheDatabaseLog)
            << "Failed to delete the tile sets of outdated tiles:" << query.lastError().text();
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
            qCWarning(QGCTileCacheDatabaseLog)
                << "Failed to prepare export of a data version:" << query.lastError().text();
            continue;
        }
        query.addBindValue(provider->getMapName());
        query.addBindValue(ownVersions.value(cacheId));
        if (!query.exec()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to export a data version:" << query.lastError().text();
        }
    }
}

bool QGCTileCacheDatabase::_deleteTilesByIDs(const QList<quint64> &ids)
{
    if (ids.isEmpty()) {
        return true;
    }

    QSqlQuery query(_database());
    if (!query.prepare(QStringLiteral("DELETE FROM Tiles WHERE tileID IN (%1)").arg(QGCSqlHelper::placeholders(ids.size())))) {
        return false;
    }
    for (const quint64 id : ids) {
        query.addBindValue(id);
    }
    return query.exec();
}

QString QGCTileCacheDatabase::_deduplicateSetName(const QString &name)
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
        const QString candidate = QStringLiteral("%1 %2").arg(name, QStringLiteral("%1").arg(i, 4, 10, QChar('0')));
        if (!existing.contains(candidate)) {
            return candidate;
        }
    }

    return QStringLiteral("%1 %2").arg(name, QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
}

quint64 QGCTileCacheDatabase::_copyTilesForSet(QSqlDatabase srcDB, quint64 srcSetID, quint64 dstSetID,
                                               quint64& currentCount, quint64 tileCount, int& lastProgress,
                                               ProgressCallback progressCb, quint64* tilesIteratedOut,
                                               const QSet<int>& skippedTypes, bool useTransaction)
{
    QSqlQuery subQuery(srcDB);
    subQuery.setForwardOnly(true);
    if (!subQuery.prepare("SELECT T.hash, T.format, T.tile, T.type, T.date FROM Tiles T "
                          "INNER JOIN SetTiles S ON T.tileID = S.tileID WHERE S.setID = ?")) {
        if (tilesIteratedOut) *tilesIteratedOut = 0;
        return 0;
    }
    subQuery.addBindValue(srcSetID);
    if (!subQuery.exec()) {
        if (tilesIteratedOut) *tilesIteratedOut = 0;
        return 0;
    }

    quint64 tilesFound = 0;
    quint64 tilesLinked = 0;

    std::unique_ptr<QGCSqlHelper::Transaction> txn;
    if (useTransaction) {
        txn = std::make_unique<QGCSqlHelper::Transaction>(_database());
        if (!txn->ok()) {
            qCWarning(QGCTileCacheDatabaseLog) << "Failed to start transaction for merge import";
            if (tilesIteratedOut) *tilesIteratedOut = 0;
            return 0;
        }
    }

    QSqlQuery cQuery(_database());
    while (subQuery.next()) {
        tilesFound++;
        const QString hash = subQuery.value(0).toString();
        const QString format = subQuery.value(1).toString();
        const QByteArray img = subQuery.value(2).toByteArray();
        const int tileType = subQuery.value(3).toInt();
        const quint64 tileDate = subQuery.value(4).toULongLong();

        quint64 importTileID = 0;
        if (skippedTypes.contains(tileType)) {
            // Counted as found and not linked, like a tile this cache already has
        } else if (cQuery.prepare("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, ?, ?, ?, ?, ?)")) {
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
        if (tilesIteratedOut) *tilesIteratedOut = tilesFound;
        return 0;
    }

    if (tilesIteratedOut) *tilesIteratedOut = tilesFound;
    return tilesLinked;
}
