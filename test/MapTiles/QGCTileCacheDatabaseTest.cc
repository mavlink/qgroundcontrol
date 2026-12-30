#include "QGCTileCacheDatabaseTest.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMap>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <QtSql/QSqlRecord>

#include "Fixtures/FileFixtures.h"
#include "MBTilesTestFile.h"
#include "MapProvider.h"
#include "QGCCacheTile.h"
#include "QGCMapUrlEngine.h"
#include "QGCSqlHelper.h"
#include "QGCTile.h"
#include "QGCTileCacheDatabase.h"

static const QString kFixedProviderType = QStringLiteral("Bing Road");
static const QString kImportedMapType = QStringLiteral("MBTiles Imported");

/// The rows that a query of the tile cache gives, each with its values joined by "|"
static QStringList tileCacheRows(const QGCTileCacheDatabase& db, const QString& sql)
{
    QSqlQuery query(db.database());
    if (!query.exec(sql)) {
        return {query.lastError().text()};
    }
    QStringList rows;
    while (query.next()) {
        QStringList values;
        for (int i = 0; i < query.record().count(); i++) {
            values.append(query.value(i).toString());
        }
        rows.append(values.join(QLatin1Char('|')));
    }
    return rows;
}

std::unique_ptr<QGCTileCacheDatabase> QGCTileCacheDatabaseTest::_createInitializedDB()
{
    auto db = std::make_unique<QGCTileCacheDatabase>(tempFilePath("tiles.db"));
    if (!db->init() || !db->connectDB()) {
        return nullptr;
    }
    return db;
}

void QGCTileCacheDatabaseTest::_insertTileSet(QGCTileCacheDatabase* db, const QString& name, quint64& outSetID)
{
    QSqlQuery query(db->database());
    QVERIFY(query.prepare("INSERT INTO TileSets(name, date) VALUES(?, ?)"));
    query.addBindValue(name);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());
    QVERIFY(query.exec());
    outSetID = query.lastInsertId().toULongLong();
}

void QGCTileCacheDatabaseTest::_insertDownloadRecord(QGCTileCacheDatabase* db, quint64 setID, const QString& hash, int state)
{
    QSqlQuery query(db->database());
    QVERIFY(query.prepare("INSERT OR IGNORE INTO TilesDownload(setID, hash, type, x, y, z, state) VALUES(?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(setID);
    query.addBindValue(hash);
    query.addBindValue(0);
    query.addBindValue(0);
    query.addBindValue(0);
    query.addBindValue(1);
    query.addBindValue(state);
    QVERIFY(query.exec());
}

void QGCTileCacheDatabaseTest::_testInitWithValidPath()
{
    QGCTileCacheDatabase db(tempFilePath("tiles.db"));
    QVERIFY(!db.isValid());
    QVERIFY(!db.hasFailed());

    QVERIFY(db.init());
    QVERIFY(db.isValid());
    QVERIFY(!db.hasFailed());
}

void QGCTileCacheDatabaseTest::_testInitWithEmptyPath()
{
    // Expected: critical about missing cache directory
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtCriticalMsg, QRegularExpression("Could not find suitable cache directory"));

    const QString emptyPath;
    QGCTileCacheDatabase db(emptyPath);
    QVERIFY(!db.init());
    verifyExpectedLogMessage();
    QVERIFY(db.hasFailed());
    QVERIFY(!db.isValid());
}

void QGCTileCacheDatabaseTest::_testConnectDisconnect()
{
    QGCTileCacheDatabase db(tempFilePath("tiles.db"));
    QVERIFY(db.init());

    QVERIFY(db.connectDB());
    QVERIFY(db.isValid());

    db.disconnectDB();

    QVERIFY(db.connectDB());
    QVERIFY(db.isValid());

    db.disconnectDB();
}

void QGCTileCacheDatabaseTest::_testDefaultTileSetCreated()
{
    auto db = _createInitializedDB();
    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
    QCOMPARE(sets[0].name, QStringLiteral("Default Tile Set"));
}

void QGCTileCacheDatabaseTest::_testSaveTileAndGetTile()
{
    auto db = _createInitializedDB();

    const QString hash = QStringLiteral("test_hash_1234");
    const QString format = QStringLiteral("png");
    const QByteArray img("fake_tile_data_bytes");
    QVERIFY(UrlFactory::getMapIdFromProviderType(kFixedProviderType) != -1);

    QVERIFY(db->saveTile(hash, format, img, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    auto tile = db->getTile(hash);
    QVERIFY(tile != nullptr);
    QCOMPARE(tile->hash, hash);
    QCOMPARE(tile->format, format);
    QCOMPARE(tile->img, img);
    QCOMPARE(tile->type, kFixedProviderType);
}

void QGCTileCacheDatabaseTest::_testGetTileNotFound()
{
    auto db = _createInitializedDB();
    auto tile = db->getTile(QStringLiteral("nonexistent_hash"));
    QVERIFY(tile == nullptr);
}

void QGCTileCacheDatabaseTest::_testFindTile()
{
    auto db = _createInitializedDB();

    const QString hash = QStringLiteral("findme_hash");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto id = db->findTile(hash);
    QVERIFY(id.has_value());
    QVERIFY(id.value() != 0);

    const auto missing = db->findTile(QStringLiteral("no_such_hash"));
    QVERIFY(!missing.has_value());
}

void QGCTileCacheDatabaseTest::_testGetTileSetsMultiple()
{
    auto db = _createInitializedDB();

    quint64 customSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("My Custom Set"), customSetID);
    QVERIFY(customSetID != 0);

    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 2);

    bool foundDefault = false;
    bool foundCustom = false;
    for (const auto& rec : sets) {
        if (rec.defaultSet) {
            foundDefault = true;
        }
        if (rec.name == QStringLiteral("My Custom Set")) {
            foundCustom = true;
        }
    }
    QVERIFY(foundDefault);
    QVERIFY(foundCustom);
}

void QGCTileCacheDatabaseTest::_testRenameTileSet()
{
    auto db = _createInitializedDB();

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("Original Name"), setID);

    QVERIFY(db->renameTileSet(setID, QStringLiteral("New Name")));

    const auto foundID = db->findTileSetID(QStringLiteral("New Name"));
    QVERIFY(foundID.has_value());
    QCOMPARE(foundID.value(), setID);
}

void QGCTileCacheDatabaseTest::_testFindTileSetID()
{
    auto db = _createInitializedDB();

    const auto foundID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(foundID.has_value());
    QVERIFY(foundID.value() != 0);

    const auto missingID = db->findTileSetID(QStringLiteral("No Such Set"));
    QVERIFY(!missingID.has_value());
}

void QGCTileCacheDatabaseTest::_testDeleteTileSet()
{
    auto db = _createInitializedDB();

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("ToDelete"), setID);
    QCOMPARE(db->getTileSets().size(), 2);

    QVERIFY(db->deleteTileSet(setID));

    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
}

void QGCTileCacheDatabaseTest::_testDeleteCachedTilesKeepsOfflineSets()
{
    auto db = _createInitializedDB();
    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), setID);

    const QByteArray data(100, 'C');
    QVERIFY(db->saveTile(QStringLiteral("cached"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("of the set"), QStringLiteral("png"), data, kFixedProviderType, setID));
    // A tile that a map saved before the set was made of its area is in both
    QVERIFY(db->saveTile(QStringLiteral("in both"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("in both"), QStringLiteral("png"), data, kFixedProviderType, setID));

    QVERIFY(db->deleteCachedTiles());

    QVERIFY(!db->findTile(QStringLiteral("cached")).has_value());
    QVERIFY(db->findTile(QStringLiteral("of the set")).has_value());
    QVERIFY(db->findTile(QStringLiteral("in both")).has_value());
    QCOMPARE(db->computeSetTotals(setID, false, 2, kFixedProviderType).savedTileCount, 2U);
    QCOMPARE(db->getTileSets().size(), 2);
    // The cache takes tiles as before
    QVERIFY(db->saveTile(QStringLiteral("cached later"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
}

void QGCTileCacheDatabaseTest::_testComputeTotals()
{
    auto db = _createInitializedDB();

    const QByteArray data10(10, 'A');
    const QByteArray data20(20, 'B');
    QVERIFY(db->saveTile(QStringLiteral("ct1"), QStringLiteral("png"), data10, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("ct2"), QStringLiteral("png"), data20, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const TotalsResult totals = db->computeTotals();
    QCOMPARE(totals.totalCount, static_cast<quint32>(2));
    QCOMPARE(totals.totalSize, static_cast<quint64>(30));
    QCOMPARE(totals.defaultCount, static_cast<quint32>(2));
    QCOMPARE(totals.defaultSize, static_cast<quint64>(30));
}

void QGCTileCacheDatabaseTest::_testComputeSetTotalsDefault()
{
    auto db = _createInitializedDB();

    const QByteArray data(15, 'X');
    QVERIFY(db->saveTile(QStringLiteral("sd1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    const SetTotalsResult result = db->computeSetTotals(defaultSetID.value(), true, 0, kFixedProviderType);
    QCOMPARE(result.savedTileCount, static_cast<quint32>(1));
    QCOMPARE(result.savedTileSize, static_cast<quint64>(15));
}

void QGCTileCacheDatabaseTest::_testPruneCache()
{
    auto db = _createInitializedDB();

    const QByteArray data(100, 'Z');
    QVERIFY(db->saveTile(QStringLiteral("pr1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("pr2"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    QVERIFY(db->findTile(QStringLiteral("pr1")).has_value());

    QVERIFY(db->pruneCache(200));

    QVERIFY(!db->findTile(QStringLiteral("pr1")).has_value());
    QVERIFY(!db->findTile(QStringLiteral("pr2")).has_value());
}

void QGCTileCacheDatabaseTest::_setTileDate(QGCTileCacheDatabase* db, const QString& hash, qint64 date)
{
    QSqlQuery query(db->database());
    QVERIFY(query.prepare(QStringLiteral("UPDATE Tiles SET date = ? WHERE hash = ?")));
    query.addBindValue(date);
    query.addBindValue(hash);
    QVERIFY(query.exec());
    QCOMPARE(query.numRowsAffected(), 1);
}

void QGCTileCacheDatabaseTest::_testPruneCacheKeepsTilesUsedLately()
{
    auto db = _createInitializedDB();

    const QByteArray data(100, 'U');
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    constexpr qint64 kDay = 24 * 60 * 60;
    const QString used = QStringLiteral("saved first, used today");
    const QString second = QStringLiteral("saved second");
    const QString third = QStringLiteral("saved third");
    int daysAgo = 30;
    for (const QString& hash : {used, second, third}) {
        QVERIFY(db->saveTile(hash, QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        _setTileDate(db.get(), hash, now - (daysAgo * kDay));
        daysAgo -= 10;
    }
    db->markTileUsed(used);

    QVERIFY(db->pruneCache(data.size()));
    QVERIFY(!db->findTile(second).has_value());
    QVERIFY(db->findTile(third).has_value());
    QVERIFY(db->pruneCache(data.size()));
    QVERIFY(!db->findTile(third).has_value());
    QVERIFY(db->findTile(used).has_value());
}

void QGCTileCacheDatabaseTest::_testMarkTileUsedWritesOnlyWhatAPruneNeeds_data()
{
    QTest::addColumn<bool>("inOfflineSet");
    QTest::addColumn<int>("hoursAgo");
    QTest::addColumn<bool>("written");

    // A map reads its tiles again and again, and each write writes the image of the tile too
    QTest::newRow("marked within the day") << false << 1 << false;
    QTest::newRow("marked days ago") << false << 48 << true;
    QTest::newRow("in an offline set, which is not pruned") << true << 48 << false;
}

void QGCTileCacheDatabaseTest::_testMarkTileUsedWritesOnlyWhatAPruneNeeds()
{
    QFETCH(bool, inOfflineSet);
    QFETCH(int, hoursAgo);
    QFETCH(bool, written);

    auto db = _createInitializedDB();
    quint64 setID = QGCTileCacheDatabase::kInvalidTileSet;
    if (inOfflineSet) {
        _insertTileSet(db.get(), QStringLiteral("Offline"), setID);
    }
    const QString hash = QStringLiteral("used");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray(100, 'U'), kFixedProviderType, setID));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 date = now - (hoursAgo * 60 * 60);
    _setTileDate(db.get(), hash, date);

    db->markTileUsed(hash);

    QSqlQuery query(db->database());
    QVERIFY(query.exec(QStringLiteral("SELECT date FROM Tiles")));
    QVERIFY(query.next());
    if (written) {
        QCOMPARE_GE(query.value(0).toLongLong(), now);
    } else {
        QCOMPARE(query.value(0).toLongLong(), date);
    }
}

void QGCTileCacheDatabaseTest::_testUpdateTileDownloadState()
{
    auto db = _createInitializedDB();

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("dl_hash_1"), QGCTile::StatePending);
    _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("dl_hash_2"), QGCTile::StatePending);

    QVERIFY(db->updateTileDownloadState(defaultSetID.value(), QGCTile::StateDownloading, QStringLiteral("dl_hash_1")));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT state FROM TilesDownload WHERE hash = ?")));
        query.addBindValue(QStringLiteral("dl_hash_1"));
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), static_cast<int>(QGCTile::StateDownloading));
    }

    // A tile is saved and leaves the list together, or neither: one lost in between would never be asked for again
    const auto saveTile = [&db, &defaultSetID]() {
        return db->saveTile(QStringLiteral("dl_hash_1"), QStringLiteral("png"), QByteArray(10, 'D'), kFixedProviderType, defaultSetID.value());
    };
    const QString listed = QStringLiteral("SELECT hash FROM TilesDownload ORDER BY hash");
    QSqlQuery trigger(db->database());
    QVERIFY(trigger.exec(QStringLiteral("CREATE TRIGGER refuse BEFORE DELETE ON TilesDownload BEGIN SELECT RAISE(ABORT, 'refused'); END")));
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("refused")));
    QVERIFY(!saveTile());
    verifyExpectedLogMessage();
    QVERIFY(!db->findTile(QStringLiteral("dl_hash_1")));
    QCOMPARE(tileCacheRows(*db, listed), (QStringList{QStringLiteral("dl_hash_1"), QStringLiteral("dl_hash_2")}));

    QVERIFY(trigger.exec(QStringLiteral("DROP TRIGGER refuse")));
    QVERIFY(saveTile());
    QVERIFY(db->findTile(QStringLiteral("dl_hash_1")));
    QCOMPARE(tileCacheRows(*db, listed), QStringList{QStringLiteral("dl_hash_2")});

    QVERIFY(db->updateAllTileDownloadStates(defaultSetID.value(), QGCTile::StateError));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT state FROM TilesDownload WHERE hash = ?")));
        query.addBindValue(QStringLiteral("dl_hash_2"));
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), static_cast<int>(QGCTile::StateError));
    }
}

void QGCTileCacheDatabaseTest::_missingTilesBelongToTheirOfflineSet()
{
    auto db = _createInitializedDB();
    QVERIFY(db);
    const QString name = QStringLiteral("Partial coverage");
    const QString missing = QStringLiteral("missing");
    quint64 id = 0;
    _insertTileSet(db.get(), name, id);
    QVERIFY(db->saveTile(QStringLiteral("parent"), QStringLiteral("png"), QByteArray(10, 'P'), kFixedProviderType, id));
    _insertDownloadRecord(db.get(), id, missing, QGCTile::StateMissing);
    QVERIFY(db->dropMissingTiles(id));
    QVERIFY(db->updateAllTileDownloadStates(id, QGCTile::StatePending));
    QVERIFY(db->getTileDownloadList(id, 1).isEmpty());
    QCOMPARE(db->computeTotals().totalCount, 1U);

    const QString exported = tempFilePath(QStringLiteral("export.db"));
    QVERIFY(db->exportSets(db->getTileSets(), exported, nullptr).success);
    QVERIFY(db->deleteTileSet(id));
    QVERIFY(!db->getTile(missing));
    _insertTileSet(db.get(), QStringLiteral("Existing"), id);
    QVERIFY(db->importSetsMerge(exported, nullptr).success);
    const auto restored = db->findTileSetID(name);
    QVERIFY(restored.has_value());
    const auto marker = db->getTile(missing);
    QVERIFY(marker && marker->missing);
    QCOMPARE(marker->tileSet, restored.value());

    QVERIFY(db->saveTile(missing, QStringLiteral("png"), QByteArray(10, 'C'), kFixedProviderType, id));
    const auto found = db->getTile(missing);
    QVERIFY(found && !found->missing);
    QCOMPARE(found->img, QByteArray(10, 'C'));
}

void QGCTileCacheDatabaseTest::_testExportImportReplace()
{
    auto db = _createInitializedDB();

    const QByteArray data(50, 'E');
    QVERIFY(db->saveTile(QStringLiteral("exp1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("exp2"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto sets = db->getTileSets();
    QVERIFY(!sets.isEmpty());

    TileSetRecord defaultRec = sets[0];
    defaultRec.numTiles = 2;

    const QString exportPath = tempFilePath("export.db");
    int lastProgress = 0;
    auto progressCb = [&lastProgress](int p) { lastProgress = p; };

    const DatabaseResult exportResult = db->exportSets({defaultRec}, exportPath, progressCb);
    QVERIFY(exportResult.success);
    QVERIFY(lastProgress > 0);

    db.reset();

    auto db2 = std::make_unique<QGCTileCacheDatabase>(tempFilePath("tiles2.db"));
    QVERIFY(db2->init());
    QVERIFY(db2->connectDB());

    QVERIFY(!db2->findTile(QStringLiteral("exp1")).has_value());

    const DatabaseResult importResult = db2->importSetsReplace(exportPath, nullptr);
    QVERIFY(importResult.success);
    QVERIFY(db2->isValid());

    QVERIFY(db2->findTile(QStringLiteral("exp1")).has_value());
    QVERIFY(db2->findTile(QStringLiteral("exp2")).has_value());
}

void QGCTileCacheDatabaseTest::_testFailedExportKeepsTheEarlierFile_data()
{
    // The columns of the cache's tiles, in a view that takes the place of their table
    QTest::addColumn<QString>("columns");
    QTest::newRow("tiles cannot be read") << QStringLiteral("tileID, hash, tile, size, type, date");
    QTest::newRow("reading fails part of the way") << QStringLiteral(
        "tileID, hash, format, tile, size, type, CASE hash WHEN 'second' THEN abs(-9223372036854775807 - (hash = 'second')) ELSE date END AS date");
    QTest::newRow("a tile cannot be written") << QStringLiteral("tileID, hash, CASE hash WHEN 'second' THEN NULL ELSE format END AS format, tile, size, type, date");
}

void QGCTileCacheDatabaseTest::_testFailedExportKeepsTheEarlierFile()
{
    QFETCH(QString, columns);

    auto db = _createInitializedDB();
    QVERIFY(db);
    for (const QString& hash : {QStringLiteral("first"), QStringLiteral("second")}) {
        QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray(40, 'E'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    }
    const QString exportPath = writeTempFile(QStringLiteral("export.db"), QByteArrayLiteral("earlier export"));
    QSqlQuery query(db->database());
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE Tiles RENAME TO StoredTiles")));
    QVERIFY(query.exec(QStringLiteral("CREATE VIEW Tiles AS SELECT %1 FROM StoredTiles").arg(columns)));
    const QDir dir(tempDirPath());
    const QStringList files = dir.entryList(QDir::Files);

    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to export")));
    const DatabaseResult failed = db->exportSets(db->getTileSets(), exportPath, nullptr);
    verifyExpectedLogMessage();
    QVERIFY(!failed.success);
    QVERIFY(!failed.errorString.isEmpty());
    QCOMPARE(TestFixtures::readFile(exportPath), QByteArrayLiteral("earlier export"));
    QCOMPARE(dir.entryList(QDir::Files), files);

    // One that succeeds takes its place
    QVERIFY(query.exec(QStringLiteral("DROP VIEW Tiles")));
    QVERIFY(query.exec(QStringLiteral("ALTER TABLE StoredTiles RENAME TO Tiles")));
    const DatabaseResult result = db->exportSets(db->getTileSets(), exportPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(dir.entryList(QDir::Files), files);
    QGCTileCacheDatabase exported(exportPath);
    QVERIFY(exported.init() && exported.connectDB());
    QCOMPARE(exported.computeTotals().totalCount, 2U);
}

void QGCTileCacheDatabaseTest::_linkTileToSet(QGCTileCacheDatabase* db, quint64 tileID, quint64 setID)
{
    QSqlQuery query(db->database());
    QVERIFY(query.prepare("INSERT OR IGNORE INTO SetTiles(tileID, setID) VALUES(?, ?)"));
    query.addBindValue(tileID);
    query.addBindValue(setID);
    QVERIFY(query.exec());
}

void QGCTileCacheDatabaseTest::_testGetTileDownloadList()
{
    auto db = _createInitializedDB();

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("dl_a"), QGCTile::StatePending);
    _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("dl_b"), QGCTile::StatePending);
    _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("dl_c"), QGCTile::StatePending);

    const QList<QGCTile> tiles = db->getTileDownloadList(defaultSetID.value(), 2);
    QCOMPARE(tiles.size(), 2);

    QStringList hashes;
    for (const auto& t : tiles) {
        hashes.append(t.hash);
    }
    QVERIFY(hashes.contains(QStringLiteral("dl_a")));
    QVERIFY(hashes.contains(QStringLiteral("dl_b")));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT state FROM TilesDownload WHERE hash = 'dl_a'")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), static_cast<int>(QGCTile::StateDownloading));
    }
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT state FROM TilesDownload WHERE hash = 'dl_b'")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), static_cast<int>(QGCTile::StateDownloading));
    }
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT state FROM TilesDownload WHERE hash = 'dl_c'")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), static_cast<int>(QGCTile::StatePending));
    }
}

void QGCTileCacheDatabaseTest::_testImportSetsMerge()
{
    auto dbSrc = _createInitializedDB();

    const QByteArray data(40, 'M');
    QVERIFY(dbSrc->saveTile(QStringLiteral("exp_m1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(dbSrc->saveTile(QStringLiteral("exp_m2"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto srcSets = dbSrc->getTileSets();
    QVERIFY(!srcSets.isEmpty());
    TileSetRecord srcRec = srcSets[0];
    srcRec.numTiles = 2;

    const QString exportPath = tempFilePath("merge_export.db");
    const DatabaseResult exportResult = dbSrc->exportSets({srcRec}, exportPath, nullptr);
    QVERIFY(exportResult.success);
    dbSrc.reset();

    auto dbTgt = std::make_unique<QGCTileCacheDatabase>(tempFilePath("merge_target.db"));
    QVERIFY(dbTgt->init());
    QVERIFY(dbTgt->connectDB());

    QVERIFY(dbTgt->saveTile(QStringLiteral("trg_m1"), QStringLiteral("png"), QByteArray(25, 'N'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    int lastProgress = 0;
    auto progressCb = [&lastProgress](int p) { lastProgress = p; };

    const DatabaseResult importResult = dbTgt->importSetsMerge(exportPath, progressCb);
    QVERIFY(importResult.success);
    QVERIFY(lastProgress > 0);

    QVERIFY(dbTgt->findTile(QStringLiteral("trg_m1")).has_value());
    QVERIFY(dbTgt->findTile(QStringLiteral("exp_m1")).has_value());
    QVERIFY(dbTgt->findTile(QStringLiteral("exp_m2")).has_value());
}

void QGCTileCacheDatabaseTest::_testFailedMergeKeepsTheCache_data()
{
    // What this cache refuses to write for the second tile set of the file
    QTest::addColumn<QString>("refused");
    QTest::newRow("tile") << QStringLiteral("INSERT ON Tiles WHEN NEW.hash = 'second'");
    QTest::newRow("tile of the set") << QStringLiteral("INSERT ON SetTiles WHEN (SELECT hash FROM Tiles WHERE tileID = NEW.tileID) = 'second'");
    QTest::newRow("tile count") << QStringLiteral("UPDATE ON TileSets WHEN NEW.name = 'Second'");
}

void QGCTileCacheDatabaseTest::_testFailedMergeKeepsTheCache()
{
    QFETCH(QString, refused);

    const QString importPath = tempFilePath("other.db");
    const QByteArray data(40, 'M');
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init() && other.connectDB());
        for (const QString& name : {QStringLiteral("First"), QStringLiteral("Second")}) {
            quint64 id = 0;
            QVERIFY_NO_FAILURE(_insertTileSet(&other, name, id));
            QVERIFY(other.saveTile(name.toLower(), QStringLiteral("png"), data, kFixedProviderType, id));
            QVERIFY(other.saveTile(QStringLiteral("shared"), QStringLiteral("png"), data, kFixedProviderType, id));
        }
    }

    auto db = _createInitializedDB();
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("shared"), QStringLiteral("png"), QByteArray(20, 'O'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    const QString sets = QStringLiteral("SELECT name, numTiles FROM TileSets WHERE defaultSet = 0 ORDER BY name");
    QSqlQuery trigger(db->database());
    QVERIFY(trigger.exec(QStringLiteral("CREATE TRIGGER refuse BEFORE %1 BEGIN SELECT RAISE(ABORT, 'refused'); END").arg(refused)));

    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("refused")));
    const DatabaseResult failed = db->importSetsMerge(importPath, nullptr);
    verifyExpectedLogMessage();
    QVERIFY(!failed.success);
    QVERIFY(!failed.errorString.isEmpty());
    QCOMPARE(tileCacheRows(*db, sets), QStringList());
    QCOMPARE(db->computeTotals().totalCount, 1U);

    // Imported again, each set is there once. A tile that the cache has already is no error, and stays as it is.
    QVERIFY(trigger.exec(QStringLiteral("DROP TRIGGER refuse")));
    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(tileCacheRows(*db, sets), (QStringList{QStringLiteral("First|2"), QStringLiteral("Second|2")}));
    QCOMPARE(db->computeTotals().totalCount, 3U);
    QCOMPARE(db->getTile(QStringLiteral("shared"))->img, QByteArray(20, 'O'));
}

void QGCTileCacheDatabaseTest::_testComputeSetTotalsNonDefault()
{
    auto db = _createInitializedDB();

    quint64 customSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Stats Set"), customSetID);
    QVERIFY(customSetID != 0);

    const QByteArray data20(20, 'A');
    const QByteArray data30(30, 'B');
    QVERIFY(db->saveTile(QStringLiteral("st1"), QStringLiteral("png"), data20, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("st2"), QStringLiteral("png"), data30, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto tile1 = db->findTile(QStringLiteral("st1"));
    const auto tile2 = db->findTile(QStringLiteral("st2"));
    QVERIFY(tile1.has_value());
    QVERIFY(tile2.has_value());

    _linkTileToSet(db.get(), tile1.value(), customSetID);
    _linkTileToSet(db.get(), tile2.value(), customSetID);

    const SetTotalsResult result = db->computeSetTotals(customSetID, false, 5, kFixedProviderType);
    QCOMPARE(result.savedTileCount, static_cast<quint32>(2));
    QCOMPARE(result.savedTileSize, static_cast<quint64>(50));
}

void QGCTileCacheDatabaseTest::_testSaveDuplicateTile()
{
    auto db = _createInitializedDB();

    const QByteArray data1(10, 'X');
    const QByteArray data2(10, 'Y');

    QVERIFY(db->saveTile(QStringLiteral("dup_hash"), QStringLiteral("png"), data1, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    const std::optional<quint64> tileID = db->findTile(QStringLiteral("dup_hash"));
    QVERIFY(tileID.has_value());

    // A second save of the hash replaces the body: a cached tile a consumer rejected (treating it
    // as a miss) must not outlive the fetch that corrects it
    QVERIFY(db->saveTile(QStringLiteral("dup_hash"), QStringLiteral("png"), data2, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    auto tile = db->getTile(QStringLiteral("dup_hash"));
    QVERIFY(tile != nullptr);
    QCOMPARE(tile->img, data2);
    // The same row: the sets holding the tile keep it
    QCOMPARE(db->findTile(QStringLiteral("dup_hash")), tileID);
}

void QGCTileCacheDatabaseTest::_testOperationsAfterDisconnect()
{
    auto db = _createInitializedDB();
    db->disconnectDB();

    const char* categoryPattern = "MapTiles.QGCTileCacheDatabase";
    const QRegularExpression disconnectedPattern(QStringLiteral("Database not connected"));

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(!db->saveTile(QStringLiteral("x"), QStringLiteral("png"), QByteArray("d"), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    verifyExpectedLogMessage();

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(db->getTile(QStringLiteral("x")) == nullptr);
    verifyExpectedLogMessage();

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(!db->findTile(QStringLiteral("x")).has_value());
    verifyExpectedLogMessage();

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(db->getTileSets().isEmpty());
    verifyExpectedLogMessage();

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    const TotalsResult totals = db->computeTotals();
    verifyExpectedLogMessage();
    QCOMPARE(totals.totalCount, static_cast<quint32>(0));
    QCOMPARE(totals.totalSize, static_cast<quint64>(0));

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(!db->pruneCache(100));
    verifyExpectedLogMessage();

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(!db->deleteCachedTiles());
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testPruneCacheCleansSetTiles()
{
    auto db = _createInitializedDB();

    const QByteArray data(100, 'P');
    QVERIFY(db->saveTile(QStringLiteral("ps1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("ps2"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM SetTiles")));
        QVERIFY(query.next());
        QVERIFY(query.value(0).toInt() >= 2);
    }

    QVERIFY(db->pruneCache(200));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM SetTiles")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

    QVERIFY(!db->findTile(QStringLiteral("ps1")).has_value());
    QVERIFY(!db->findTile(QStringLiteral("ps2")).has_value());
}

void QGCTileCacheDatabaseTest::_testDeleteTileSetCleansTiles()
{
    auto db = _createInitializedDB();

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("CleanupSet"), setID);
    QVERIFY(setID != 0);

    QVERIFY(db->saveTile(QStringLiteral("cleanup1"), QStringLiteral("png"), QByteArray(50, 'C'), kFixedProviderType, setID));

    QVERIFY(db->findTile(QStringLiteral("cleanup1")).has_value());

    QVERIFY(db->deleteTileSet(setID));

    QVERIFY(!db->findTile(QStringLiteral("cleanup1")).has_value());

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT COUNT(*) FROM SetTiles WHERE setID = ?")));
        query.addBindValue(setID);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }
}

void QGCTileCacheDatabaseTest::_testDeleteTileSetOfMoreTilesThanAStatementHasParameters()
{
    auto db = _createInitializedDB();

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("Large Set"), setID);
    // SQLite's own limit is 32766 parameters, which a build of it can raise to 250000
    constexpr int kTileCount = 250001;
    QSqlQuery query(db->database());
    QVERIFY(query.exec(QStringLiteral("WITH RECURSIVE counter(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM counter WHERE i < %1) "
                                      "INSERT INTO Tiles(hash, format, size, type) SELECT 'large_' || i, 'png', 1, 1 FROM counter")
                           .arg(kTileCount)));
    QVERIFY(query.exec(QStringLiteral("INSERT INTO SetTiles(tileID, setID) SELECT tileID, %1 FROM Tiles").arg(setID)));
    QCOMPARE(db->computeTotals().totalCount, static_cast<quint32>(kTileCount));

    QVERIFY(db->deleteTileSet(setID));
    QCOMPARE(db->computeTotals().totalCount, 0U);
}

void QGCTileCacheDatabaseTest::_testDeletedTilesGiveTheirSpaceBack_data()
{
    QTest::addColumn<bool>("autoVacuum");
    QTest::newRow("in batches") << true;
    QTest::newRow("by a rebuild, in a file from before auto-vacuum") << false;
}

void QGCTileCacheDatabaseTest::_testDeletedTilesGiveTheirSpaceBack()
{
    QFETCH(bool, autoVacuum);

    const QString path = tempFilePath("tiles.db");
    if (!autoVacuum) {
        // The mode of a file is set by its first table
        QGCSqlHelper::ScopedConnection file(path);
        QSqlQuery query(file.database());
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE DataVersions (provider TEXT PRIMARY KEY NOT NULL, version TEXT NOT NULL)")));
    }
    auto db = _createInitializedDB();
    QVERIFY(db);
    const auto pragmaValue = [&db](const QString& name) {
        QSqlQuery query(db->database());
        return (query.exec(QStringLiteral("PRAGMA %1").arg(name)) && query.next()) ? query.value(0).toInt() : -1;
    };
    QCOMPARE(pragmaValue(QStringLiteral("auto_vacuum")), autoVacuum ? 2 : 0);

    constexpr int kTileCount = 40;
    constexpr qint64 kTileSize = 64 * 1024;
    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("Large Set"), setID);
    for (int i = 0; i < kTileCount; i++) {
        QVERIFY(db->saveTile(QStringLiteral("large_%1").arg(i), QStringLiteral("png"), QByteArray(kTileSize, 'T'), kFixedProviderType, setID));
    }
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(10, 'K'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->deleteTileSet(setID));

    constexpr int kBatchPages = 100;
    const int freePages = pragmaValue(QStringLiteral("freelist_count"));
    QCOMPARE_GT(freePages, 2 * kBatchPages);
    const qint64 firstLeft = db->releaseFreePages(kBatchPages);
    if (autoVacuum) {
        // A batch at a time, so that other tasks can run in between
        QCOMPARE_LT(firstLeft, freePages);
        QCOMPARE_GE(firstLeft, freePages - kBatchPages);
        for (qint64 left = firstLeft; left > 0;) {
            const qint64 nextLeft = db->releaseFreePages(kBatchPages);
            QCOMPARE_LT(nextLeft, left);
            left = nextLeft;
        }
    } else {
        QCOMPARE(firstLeft, 0);
    }

    // At once, not when the cache is closed
    QCOMPARE(pragmaValue(QStringLiteral("freelist_count")), 0);
    QCOMPARE(pragmaValue(QStringLiteral("auto_vacuum")), 2);
    QCOMPARE_LT(QFileInfo(path).size(), kTileCount * kTileSize / 4);
    QVERIFY(db->findTile(QStringLiteral("kept")).has_value());
}

void QGCTileCacheDatabaseTest::_testUpdateDataVersion()
{
    auto db = _createInitializedDB();

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');
    quint64 offlineSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), offlineSetID);

    // A cache with no tiles of the provider has nothing to discard
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));

    QVERIFY(db->saveTile(QStringLiteral("terrain_default"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    // A tile in an offline set is as outdated as one in the default set
    QVERIFY(db->saveTile(QStringLiteral("terrain_offline"), QStringLiteral("png"), data, terrain, offlineSetID));
    QVERIFY(db->saveTile(QStringLiteral("imagery"), QStringLiteral("png"), data, kFixedProviderType, offlineSetID));

    // The version is kept with the tiles, so it survives a restart
    db->disconnectDB();
    QVERIFY(db->connectDB());
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("terrain_default")).has_value());

    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(true));
    QVERIFY(!db->findTile(QStringLiteral("terrain_default")).has_value());
    QVERIFY(!db->findTile(QStringLiteral("terrain_offline")).has_value());
    QVERIFY(db->findTile(QStringLiteral("imagery")).has_value());
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM SetTiles")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(false));

    // A newer version is recorded, but with no tile of the old one left nothing was deleted
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.2")), std::optional<bool>(false));
    QVERIFY(db->saveTile(QStringLiteral("terrain_current"), QStringLiteral("png"), data, terrain, offlineSetID));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.2")), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("terrain_current")).has_value());
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(true));

    // Tiles with no recorded version were downloaded since the cache was last without one, as
    // after it was cleared: they are current, and the first check only records their version
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("DELETE FROM DataVersions")));
    }
    QVERIFY(db->saveTile(QStringLiteral("terrain_unchecked"), QStringLiteral("png"), data, terrain, offlineSetID));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("terrain_unchecked")).has_value());
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.2")), std::optional<bool>(true));
    QVERIFY(!db->findTile(QStringLiteral("terrain_unchecked")).has_value());

    // Finding a provider's tiles must not read every tile of a cache that can hold gigabytes
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("EXPLAIN QUERY PLAN DELETE FROM Tiles WHERE type = 1")));
        QVERIFY(query.next());
        QVERIFY2(query.value(3).toString().contains(QStringLiteral("idx_tiles_type")), qPrintable(query.value(3).toString()));
    }

    // A cleared cache has no such tiles, and still knows the version this session saw published: terrain
    // downloaded from here on is of that version, not of whichever one the next session finds
    QVERIFY(db->deleteCachedTiles());
    QVERIFY(db->saveTile(QStringLiteral("terrain_after_clear"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.3")), std::optional<bool>(true));
    QVERIFY(!db->findTile(QStringLiteral("terrain_after_clear")).has_value());

    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression(QStringLiteral("provider not found for type")));
    QVERIFY(!db->updateDataVersion(QStringLiteral("No Such Provider"), QStringLiteral("1.0.0")).has_value());
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testUpdateDataVersionKeepsTheTilesWhenTheVersionIsNotWritten()
{
    auto db = _createInitializedDB();

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');
    quint64 offlineSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), offlineSetID);
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));
    QVERIFY(db->saveTile(QStringLiteral("terrain_default"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("terrain_offline"), QStringLiteral("png"), data, terrain, offlineSetID));

    QSqlQuery query(db->database());
    QVERIFY(query.exec(QStringLiteral(
        "CREATE TRIGGER refuse_version BEFORE INSERT ON DataVersions "
        "BEGIN SELECT RAISE(ABORT, 'refused'); END")));

    // The tiles are deleted before the version is written: both must be undone together
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to record the data version")));
    QVERIFY(!db->updateDataVersion(terrain, QStringLiteral("1.0.1")).has_value());
    verifyExpectedLogMessage();

    QVERIFY(db->findTile(QStringLiteral("terrain_default")).has_value());
    QVERIFY(db->findTile(QStringLiteral("terrain_offline")).has_value());
    QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM SetTiles")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 2);
    QVERIFY(query.exec(QStringLiteral("SELECT version FROM DataVersions")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("1.0.0"));

    QVERIFY(query.exec(QStringLiteral("DROP TRIGGER refuse_version")));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(true));
}

void QGCTileCacheDatabaseTest::_testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong_data()
{
    QTest::addColumn<bool>("byReplaceImport");

    QTest::newRow("the published version changed") << false;
    QTest::newRow("a replace import of unknown version") << true;
}

void QGCTileCacheDatabaseTest::_testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong()
{
    QFETCH(bool, byReplaceImport);

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');

    auto db = _createInitializedDB();
    if (!byReplaceImport) {
        QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));
    }

    // Two offline terrain sets with tiles: one downloaded in full, one stopped part of the way
    const QString completeName = QStringLiteral("Complete Elevation");
    const QString pausedName = QStringLiteral("Paused Elevation");
    quint64 tilesSaved = 0;
    for (const QString& name : {completeName, pausedName}) {
        const double latitude = (name == completeName) ? 47.38 : 46.38;
        const auto setID = db->createTileSet(name, terrain, latitude, 8.54, latitude - 0.01, 8.55, 12, 13, terrain, 2);
        QVERIFY(setID.has_value());
        QList<QGCTile> toDownload = db->getTileDownloadList(*setID, 100);
        QVERIFY(toDownload.size() >= 2);
        if (name == pausedName) {
            toDownload.removeLast();
        }
        for (const QGCTile& tile : toDownload) {
            QVERIFY(db->saveTile(tile.hash, QStringLiteral("png"), data, terrain, *setID));
            tilesSaved++;
        }
    }
    // One that has downloaded nothing yet
    const QString emptyName = QStringLiteral("Empty Elevation");
    QVERIFY(db->createTileSet(emptyName, terrain, 45.38, 8.54, 45.37, 8.55, 13, 13, terrain, 1).has_value());
    // A set of another provider
    const QString imageryName = QStringLiteral("Imagery");
    const auto imagerySetID = db->createTileSet(imageryName, kFixedProviderType, 47.38, 8.54, 47.37, 8.55, 12, 12, kFixedProviderType, 1);
    QVERIFY(imagerySetID.has_value());
    QVERIFY(db->saveTile(QStringLiteral("imagery"), QStringLiteral("png"), data, kFixedProviderType, *imagerySetID));
    // Terrain in no offline set
    const QString looseHash = UrlFactory::getTileHash(terrain, 1, 1, 5);
    QVERIFY(db->saveTile(looseHash, QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    tilesSaved++;

    if (byReplaceImport) {
        db.reset();
        db = std::make_unique<QGCTileCacheDatabase>(tempFilePath("tiles2.db"));
        QVERIFY(db->init());
        QVERIFY(db->connectDB());
        const DatabaseResult result = db->importSetsReplace(tempFilePath("tiles.db"), nullptr);
        QVERIFY(result.success);
        QCOMPARE(result.tilesLeftOut, tilesSaved);
    } else {
        QList<DeletedTileSet> deletedSets;
        QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1"), &deletedSets), std::optional<bool>(true));
        // Their user is told which sets to create again
        QStringList deletedNames;
        for (const DeletedTileSet& set : deletedSets) {
            deletedNames.append(set.name);
        }
        QCOMPARE(deletedNames, (QStringList{completeName, emptyName, pausedName}));
    }

    // Nothing downloads the terrain again: left without it, a set would look complete
    QVERIFY(!db->findTileSetID(completeName).has_value());
    QVERIFY(!db->findTileSetID(pausedName).has_value());
    QVERIFY(!db->findTileSetID(emptyName).has_value());
    QVERIFY(!db->findTile(looseHash).has_value());
    {
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM Tiles WHERE type = %1").arg(UrlFactory::cacheIdFromProviderType(terrain))));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
        // What the deleted sets had left to download went with them
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM TilesDownload WHERE setID NOT IN (SELECT setID FROM TileSets)")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

    QVERIFY(db->findTileSetID(imageryName).has_value());
    QVERIFY(db->findTile(QStringLiteral("imagery")).has_value());
}

void QGCTileCacheDatabaseTest::_testInitKeepsTheCacheWhenDataVersionsCannotBeCreated()
{
    {
        auto db = _createInitializedDB();
        QVERIFY(db->saveTile(QStringLiteral("imagery"), QStringLiteral("png"), QByteArray(50, 'I'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        // A cache from before the table existed, in which creating it fails: SQLite refuses a
        // table named like an index
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("DROP TABLE DataVersions")));
        QVERIFY(query.exec(QStringLiteral("CREATE INDEX DataVersions ON Tiles(date)")));
    }

    // A failed init deletes the cache file, with the imagery and offline sets of every provider
    QGCTileCacheDatabase db(tempFilePath("tiles.db"));
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("create DataVersions")));
    QVERIFY(db.init());
    verifyExpectedLogMessage();
    QVERIFY(db.connectDB());
    QVERIFY(db.findTile(QStringLiteral("imagery")).has_value());

    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("data version lookup")));
    QVERIFY(!db.updateDataVersion(QStringLiteral("QGC Terrain"), QStringLiteral("1.0.0")).has_value());
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testImportLeavesOutTerrainOfUnknownVersion_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<QString>("ownVersion");
    QTest::addColumn<QString>("importedVersion");
    QTest::addColumn<bool>("exported");
    QTest::addColumn<bool>("terrainImported");

    // This cache's own terrain is of version 1.0.1, the last one it saw published. Terrain comes
    // in only if the import records that same version for it.
    const QString own = QStringLiteral("1.0.1");
    QTest::newRow("merge, version unknown") << false << own << QString() << false << false;
    QTest::newRow("merge, same version") << false << own << own << false << true;
    QTest::newRow("merge, another version") << false << own << QStringLiteral("1.0.0") << false << false;
    QTest::newRow("replace, version unknown") << true << own << QString() << false << false;
    QTest::newRow("replace, same version") << true << own << own << false << true;
    QTest::newRow("replace, another version") << true << own << QStringLiteral("1.0.0") << false << false;
    // An exported file records the version of the terrain it holds
    QTest::newRow("merge of an export, same version") << false << own << own << true << true;
    QTest::newRow("replace by an export, same version") << true << own << own << true << true;
    // A cache that has yet to see a version published cannot tell whether the import's is current
    QTest::newRow("merge into a cache with no version") << false << QString() << own << false << false;
    QTest::newRow("replace of a cache with no version") << true << QString() << own << false << false;
}

void QGCTileCacheDatabaseTest::_testImportLeavesOutTerrainOfUnknownVersion()
{
    QFETCH(bool, replace);
    QFETCH(QString, ownVersion);
    QFETCH(QString, importedVersion);
    QFETCH(bool, exported);
    QFETCH(bool, terrainImported);

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(40, 'M');

    QString importPath = tempFilePath("other.db");
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        if (!importedVersion.isEmpty()) {
            QCOMPARE(other.updateDataVersion(terrain, importedVersion), std::optional<bool>(false));
        }
        QVERIFY(other.saveTile(QStringLiteral("other_imagery"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
        if (exported) {
            const QString exportPath = tempFilePath("export.db");
            QVERIFY(other.exportSets({other.getTileSets().constFirst()}, exportPath, nullptr).success);
            importPath = exportPath;
        } else {
            // An elevation tile set that holds no tiles yet: left out, it is named, not counted
            QVERIFY(other.createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13, terrain, 1).has_value());
        }
    }

    auto db = _createInitializedDB();
    if (!ownVersion.isEmpty()) {
        QCOMPARE(db->updateDataVersion(terrain, ownVersion), std::optional<bool>(false));
    }
    QVERIFY(db->saveTile(QStringLiteral("own_terrain"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));

    const DatabaseResult result = replace ? db->importSetsReplace(importPath, nullptr) : db->importSetsMerge(importPath, nullptr);
    QVERIFY(result.success);

    QVERIFY(db->findTile(QStringLiteral("other_imagery")).has_value());
    QCOMPARE(db->findTile(QStringLiteral("other_terrain")).has_value(), terrainImported);
    // The user is told how much was left out, and which sets, even empty ones
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(terrainImported ? 0 : 1));
    const QStringList expectedSetsLeftOut = (terrainImported || exported) ? QStringList() : QStringList{QStringLiteral("Empty Elevation")};
    QCOMPARE(result.setsLeftOut, expectedSetsLeftOut);
    // A merge leaves this cache's own terrain as it was
    QCOMPARE(db->findTile(QStringLiteral("own_terrain")).has_value(), !replace);

    // What this cache knew of the published version outlives the import, be it that it knew
    // none: terrain downloaded next is not taken for the import's version
    QVERIFY(db->saveTile(QStringLiteral("fresh_terrain"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    const QString published = ownVersion.isEmpty() ? QStringLiteral("1.0.2") : ownVersion;
    QCOMPARE(db->updateDataVersion(terrain, published), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("fresh_terrain")).has_value());
}

void QGCTileCacheDatabaseTest::_testMergeThatOnlyLeavesOutTerrainIsNotAnError()
{
    const QString importPath = tempFilePath("other.db");
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), QByteArray(40, 'M'), QStringLiteral("QGC Terrain"), QGCTileCacheDatabase::kInvalidTileSet));
    }

    auto db = _createInitializedDB();
    // The count of tiles left out says what happened: "no unique tiles" next to it would not
    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(1));
    QVERIFY(!db->findTile(QStringLiteral("other_terrain")).has_value());
}

void QGCTileCacheDatabaseTest::_testMergeOfAFileWithNoTilesNamesTheElevationSetItLeavesOut()
{
    const QString terrain = QStringLiteral("QGC Terrain");
    const QString importPath = tempFilePath("other.db");
    {
        // As an export of an elevation tile set that has downloaded nothing yet
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other.createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13, terrain, 1).has_value());
    }

    auto db = _createInitializedDB();
    // The name of the set says what happened: "no unique tiles" would not
    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(0));
    QCOMPARE(result.setsLeftOut, QStringList{QStringLiteral("Empty Elevation")});
    QVERIFY(!db->findTileSetID(QStringLiteral("Empty Elevation")).has_value());
}

void QGCTileCacheDatabaseTest::_importSkipsRetiredProviders_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<bool>("hasImagery");
    QTest::newRow("merge") << false << true;
    QTest::newRow("replace") << true << true;
    QTest::newRow("merge retired only") << false << false;
    QTest::newRow("replace retired only") << true << false;
}

void QGCTileCacheDatabaseTest::_importSkipsRetiredProviders()
{
    QFETCH(bool, replace);
    QFETCH(bool, hasImagery);

    const QString path = tempFilePath("other.db");
    const QString name = QStringLiteral("Old MapQuest");
    const QByteArray data("tile");
    {
        QGCTileCacheDatabase other(path);
        QVERIFY(other.init() && other.connectDB());
        quint64 id = 0;
        QVERIFY_NO_FAILURE(_insertTileSet(&other, name, id));
        QVERIFY(other.saveTile(QStringLiteral("retired"), QStringLiteral("png"), data, kFixedProviderType, id));
        QSqlQuery query(other.database());
        QVERIFY(query.exec("UPDATE TileSets SET type = 27, typeStr = 'MapQuest Map' WHERE defaultSet = 0"));
        QVERIFY(query.exec("UPDATE Tiles SET type = 27"));
        if (hasImagery) {
            QVERIFY(other.saveTile(QStringLiteral("imagery"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        }
    }

    auto db = _createInitializedDB();
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("existing"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    const DatabaseResult result = replace ? db->importSetsReplace(path, nullptr) : db->importSetsMerge(path, nullptr);
    QCOMPARE(result.success, !replace || hasImagery);
    QCOMPARE(result.tilesLeftOut, 1ULL);
    QCOMPARE(result.setsLeftOut, QStringList{name});
    QVERIFY(!db->findTileSetID(name));
    QVERIFY(!db->findTile(QStringLiteral("retired")));
    QCOMPARE(db->findTile(QStringLiteral("imagery")).has_value(), hasImagery);
    QCOMPARE(db->findTile(QStringLiteral("existing")).has_value(), !replace || !hasImagery);
}

void QGCTileCacheDatabaseTest::_testFailedReplaceImportKeepsTheCache_data()
{
    // What is wrong with the imported file, as SQL run on a tile cache. None: the file is no database at all.
    QTest::addColumn<QString>("fileSql");
    QTest::addColumn<QString>("expectedWarning");

    QTest::newRow("not a database") << QString() << QString();
    QTest::newRow("a cache from before schema versions") << QStringLiteral("PRAGMA user_version = 0") << QString();
    QTest::newRow("a cache of a later schema version") << QStringLiteral("PRAGMA user_version = %1").arg(QGCTileCacheDatabase::kSchemaVersion + 1) << QString();
    QTest::newRow("a database of something else") << QStringLiteral("DROP TABLE SetTiles") << QString();
    QTest::newRow("no tile data column") << QStringLiteral("ALTER TABLE Tiles RENAME COLUMN tile TO unused") << QString();
    QTest::newRow("no map type column") << QStringLiteral("ALTER TABLE TileSets RENAME COLUMN typeStr TO unused") << QString();
    QTest::newRow("no tile link column") << QStringLiteral("ALTER TABLE SetTiles RENAME COLUMN tileID TO unused") << QString();
    QTest::newRow("no download state") << QStringLiteral("ALTER TABLE TilesDownload RENAME COLUMN state TO unused") << QString();
    QTest::newRow("no tiles") << QStringLiteral("DELETE FROM Tiles") << QString();
    QTest::newRow("unlinked tiles") << QStringLiteral("DELETE FROM SetTiles") << QString();
    // Found only while the tiles of the file are filtered. Terrain of unknown version that stayed would pass
    // for current at the next version check.
    QTest::newRow("terrain of unknown version cannot be deleted")
        << QStringLiteral("CREATE TRIGGER refuse_delete BEFORE DELETE ON Tiles BEGIN SELECT RAISE(ABORT, 'refused'); END") << QStringLiteral("Failed to delete outdated tiles");
    QTest::newRow("the data version cannot be recorded") << QStringLiteral("CREATE TRIGGER refuse_version BEFORE INSERT ON DataVersions BEGIN SELECT RAISE(ABORT, 'refused'); END")
                                                         << QStringLiteral("Failed to restore the data version");
}

void QGCTileCacheDatabaseTest::_testFailedReplaceImportKeepsTheCache()
{
    QFETCH(QString, fileSql);
    QFETCH(QString, expectedWarning);

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(40, 'M');

    const QString importPath = tempFilePath("other.db");
    if (fileSql.isEmpty()) {
        (void) writeTempFile("other.db", QByteArray(8192, 'x'));
    } else {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("other_imagery"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        QSqlQuery query(other.database());
        QVERIFY(query.exec(fileSql));
    }

    auto db = _createInitializedDB();
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(false));
    quint64 offlineSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), offlineSetID);
    QVERIFY(db->saveTile(QStringLiteral("own_imagery"), QStringLiteral("png"), data, kFixedProviderType, offlineSetID));
    QVERIFY(db->saveTile(QStringLiteral("own_terrain"), QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));

    if (!expectedWarning.isEmpty()) {
        expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(expectedWarning));
    }
    const DatabaseResult result = db->importSetsReplace(importPath, nullptr);
    if (!expectedWarning.isEmpty()) {
        verifyExpectedLogMessage();
    }
    QVERIFY(!result.success);
    QVERIFY(!result.errorString.isEmpty());

    QVERIFY(db->isValid());
    QVERIFY(!db->findTile(QStringLiteral("other_terrain")).has_value());
    QVERIFY(db->findTile(QStringLiteral("own_imagery")).has_value());
    QVERIFY(db->findTileSetID(QStringLiteral("Offline")).has_value());
    // Along with the version of its terrain, which the next version check goes by
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("own_terrain")).has_value());
    QVERIFY(db->saveTile(QStringLiteral("saved_later"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    db.reset();
    QCOMPARE(QDir(tempDirPath()).entryList(QDir::Files), (QStringList{QStringLiteral("other.db"), QStringLiteral("tiles.db")}));
}

void QGCTileCacheDatabaseTest::_testInterruptedReplaceImportKeepsTheCache()
{
    const QString importPath = tempFilePath("other.db");
    const QByteArray data(40, 'M');
    const auto save = [&data](QGCTileCacheDatabase& db, const QString& hash) {
        return db.saveTile(hash, QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet);
    };
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init() && other.connectDB() && save(other, QStringLiteral("imported")));
    }
    const QString hashes = QStringLiteral("SELECT hash FROM Tiles");
    const QStringList own{QStringLiteral("own")};
    const QDir dir(tempDirPath());
    const auto cacheFiles = [](const QDir& in) { return in.entryList({QStringLiteral("tiles.db*")}, QDir::Files); };

    auto db = _createInitializedDB();
    QVERIFY(db && save(*db, own.constFirst()));

    // The files as the app would leave them if it was stopped at each step
    QList<int> steps;
    bool copied = true;
    const auto stepDir = [&dir](int step) { return QDir(dir.filePath(QStringLiteral("step%1").arg(step))); };
    const DatabaseResult result = db->importSetsReplace(importPath, [&](int step) {
        steps.append(step);
        copied = copied && dir.mkpath(stepDir(step).path());
        for (const QString& name : cacheFiles(dir)) {
            copied = copied && QFile::copy(dir.filePath(name), stepDir(step).filePath(name));
        }
    });
    QVERIFY2(result.success, qPrintable(result.errorString));
    QVERIFY(copied);
    QVERIFY(steps.size() > 1);
    QCOMPARE(tileCacheRows(*db, hashes), QStringList{QStringLiteral("imported")});
    db.reset();
    for (const int step : std::as_const(steps)) {
        QGCTileCacheDatabase reopened(stepDir(step).filePath(QStringLiteral("tiles.db")));
        QVERIFY(reopened.init() && reopened.connectDB());
        QCOMPARE(tileCacheRows(reopened, hashes), (step == 100) ? QStringList{QStringLiteral("imported")} : own);
        reopened.disconnectDB();
        // The copy of the imported file can be large
        QCOMPARE(cacheFiles(stepDir(step)), QStringList{QStringLiteral("tiles.db")});
    }

    // Stopped after the cache was moved away and before the imported one was moved in
    const QDir moved = stepDir(steps.constFirst());
    QVERIFY(QFile::rename(moved.filePath(QStringLiteral("tiles.db")), moved.filePath(QStringLiteral("tiles.db.bak"))));
    QVERIFY(QFile::copy(importPath, moved.filePath(QStringLiteral("tiles.db.import"))));
    QGCTileCacheDatabase restored(moved.filePath(QStringLiteral("tiles.db")));
    QVERIFY(restored.init() && restored.connectDB());
    QCOMPARE(tileCacheRows(restored, hashes), own);
    restored.disconnectDB();
    QCOMPARE(cacheFiles(moved), QStringList{QStringLiteral("tiles.db")});
}

void QGCTileCacheDatabaseTest::_testImportSetsMergeDeduplicatesName()
{
    auto dbSrc = _createInitializedDB();

    quint64 customSetID = 0;
    _insertTileSet(dbSrc.get(), QStringLiteral("SharedName"), customSetID);
    QVERIFY(customSetID != 0);

    QVERIFY(dbSrc->saveTile(QStringLiteral("dedup_tile1"), QStringLiteral("png"), QByteArray(30, 'D'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    const auto tileID = dbSrc->findTile(QStringLiteral("dedup_tile1"));
    QVERIFY(tileID.has_value());
    _linkTileToSet(dbSrc.get(), tileID.value(), customSetID);

    const auto srcSets = dbSrc->getTileSets();
    TileSetRecord customRec;
    for (const auto& rec : srcSets) {
        if (rec.name == QStringLiteral("SharedName")) {
            customRec = rec;
            customRec.numTiles = 1;
            break;
        }
    }
    QVERIFY(customRec.setID != 0);

    const QString exportPath = tempFilePath("dedup_export.db");
    const DatabaseResult exportResult = dbSrc->exportSets({customRec}, exportPath, nullptr);
    QVERIFY(exportResult.success);
    dbSrc.reset();

    auto dbTgt = std::make_unique<QGCTileCacheDatabase>(tempFilePath("dedup_target.db"));
    QVERIFY(dbTgt->init());
    QVERIFY(dbTgt->connectDB());

    quint64 existingSetID = 0;
    _insertTileSet(dbTgt.get(), QStringLiteral("SharedName"), existingSetID);
    QVERIFY(existingSetID != 0);

    const DatabaseResult importResult = dbTgt->importSetsMerge(exportPath, nullptr);
    QVERIFY(importResult.success);

    const auto targetSets = dbTgt->getTileSets();
    bool foundOriginal = false;
    bool foundDeduped = false;
    for (const auto& rec : targetSets) {
        if (rec.name == QStringLiteral("SharedName")) {
            foundOriginal = true;
        }
        if (rec.name == QStringLiteral("SharedName 0001")) {
            foundDeduped = true;
        }
    }
    QVERIFY(foundOriginal);
    QVERIFY(foundDeduped);
}

void QGCTileCacheDatabaseTest::_testGetTileDownloadListBatch()
{
    auto db = _createInitializedDB();

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    for (int i = 0; i < 10; i++) {
        _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("batch_dl_%1").arg(i), QGCTile::StatePending);
    }

    const QList<QGCTile> tiles = db->getTileDownloadList(defaultSetID.value(), 5);
    QCOMPARE(tiles.size(), 5);

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT COUNT(*) FROM TilesDownload WHERE setID = ? AND state = ?")));
        query.addBindValue(defaultSetID.value());
        query.addBindValue(static_cast<int>(QGCTile::StateDownloading));
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 5);
    }
    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT COUNT(*) FROM TilesDownload WHERE setID = ? AND state = ?")));
        query.addBindValue(defaultSetID.value());
        query.addBindValue(static_cast<int>(QGCTile::StatePending));
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 5);
    }
}

void QGCTileCacheDatabaseTest::_testSaveTileLinksToDifferentSet()
{
    auto db = _createInitializedDB();

    quint64 setA = 0, setB = 0;
    _insertTileSet(db.get(), QStringLiteral("SetA"), setA);
    _insertTileSet(db.get(), QStringLiteral("SetB"), setB);

    const QByteArray data(10, 'A');
    QVERIFY(db->saveTile(QStringLiteral("shared_hash"), QStringLiteral("png"), data, kFixedProviderType, setA));
    QVERIFY(db->saveTile(QStringLiteral("shared_hash"), QStringLiteral("png"), data, kFixedProviderType, setB));

    auto tile = db->getTile(QStringLiteral("shared_hash"));
    QVERIFY(tile != nullptr);
    QCOMPARE(tile->img, data);

    const auto tileID = db->findTile(QStringLiteral("shared_hash"));
    QVERIFY(tileID.has_value());

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT COUNT(*) FROM SetTiles WHERE tileID = ?")));
        query.addBindValue(tileID.value());
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 2);
    }
}

void QGCTileCacheDatabaseTest::_testExportImportNoLingeringConnections()
{
    auto db1 = _createInitializedDB();

    const QByteArray data(20, 'L');
    QVERIFY(db1->saveTile(QStringLiteral("linger1"), QStringLiteral("png"), data, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto sets = db1->getTileSets();
    QVERIFY(!sets.isEmpty());
    TileSetRecord rec = sets[0];
    rec.numTiles = 1;

    const QString exportPath = tempFilePath("linger_export.db");

    const DatabaseResult exp1 = db1->exportSets({rec}, exportPath, nullptr);
    QVERIFY(exp1.success);

    const DatabaseResult exp2 = db1->exportSets({rec}, exportPath, nullptr);
    QVERIFY(exp2.success);

    auto db2 = std::make_unique<QGCTileCacheDatabase>(tempFilePath("linger_db2.db"));
    QVERIFY(db2->init());
    QVERIFY(db2->connectDB());
    const DatabaseResult imp1 = db2->importSetsMerge(exportPath, nullptr);
    QVERIFY(imp1.success);

    auto db3 = std::make_unique<QGCTileCacheDatabase>(tempFilePath("linger_db3.db"));
    QVERIFY(db3->init());
    QVERIFY(db3->connectDB());
    const DatabaseResult imp2 = db3->importSetsMerge(exportPath, nullptr);
    QVERIFY(imp2.success);
}

void QGCTileCacheDatabaseTest::_testCreateTileSet()
{
    auto db = _createInitializedDB();

    QVERIFY(UrlFactory::getMapIdFromProviderType(kFixedProviderType) != -1);

    const auto setID =
        db->createTileSet(QStringLiteral("Test Set"), QStringLiteral("TestMap"), 37.0, -122.0, 36.0, -121.0, 5, 5, kFixedProviderType, 100, QStringLiteral("-0a1b2c3d"));

    QVERIFY(setID.has_value());
    QVERIFY(setID.value() != 0);
    const QList<QGCTile> queued = db->getTileDownloadList(*setID, 1);
    QCOMPARE(queued.size(), 1);
    QVERIFY(queued.constFirst().hash.endsWith(QStringLiteral("-0a1b2c3d")));

    const auto foundID = db->findTileSetID(QStringLiteral("Test Set"));
    QVERIFY(foundID.has_value());
    QCOMPARE(foundID.value(), setID.value());

    const auto sets = db->getTileSets();
    bool found = false;
    for (const auto& rec : sets) {
        if (rec.setID == setID.value()) {
            found = true;
            QCOMPARE(rec.name, QStringLiteral("Test Set"));
            QCOMPARE(rec.minZoom, 5);
            QCOMPARE(rec.maxZoom, 5);
            break;
        }
    }
    QVERIFY(found);
}

void QGCTileCacheDatabaseTest::_testCreateTileSetQueuesTheWorldTileAtZoomZero()
{
    auto db = _createInitializedDB();

    // An offline terrain set starts at zoom 0, which has one tile. East of Greenwich and south of
    // the equator, as here near Sydney, the tile of zoom 1 is another one.
    const QString terrain = QStringLiteral("QGC Terrain");
    const auto setID = db->createTileSet(QStringLiteral("Sydney Elevation"), terrain, -33.9, 151.2, -33.91, 151.21, 0, 1, terrain, 2);
    QVERIFY(setID.has_value());

    const QList<QGCTile> queued = db->getTileDownloadList(*setID, 100);
    QCOMPARE(queued.size(), 2);
    for (const QGCTile& tile : queued) {
        const int expected = (tile.z == 0) ? 0 : 1;
        QCOMPARE(tile.x, expected);
        QCOMPARE(tile.y, expected);
        QCOMPARE(tile.hash, UrlFactory::getTileHash(terrain, expected, expected, tile.z));
    }
    QVERIFY(queued.at(0).z != queued.at(1).z);
}

void QGCTileCacheDatabaseTest::_testTilesWithoutSourceGetOne()
{
    auto db = _createInitializedDB();
    const QString custom = QStringLiteral("CustomURL Custom");
    const QString suffix = QStringLiteral("-0a1b2c3d");
    const auto hash = [&custom](int x, const QString& source) { return UrlFactory::getTileHash(custom, x, 0, 5, source); };
    const auto save = [&db](const QString& tileHash, const QString& type, const QByteArray& image) {
        return db->saveTile(tileHash, QStringLiteral("png"), image, type, QGCTileCacheDatabase::kInvalidTileSet);
    };

    // An earlier version saved tiles 1 and 2 and an unfinished set, this one tile 2 as well
    QVERIFY(save(hash(1, QString()), custom, "old 1"));
    QVERIFY(save(hash(2, QString()), custom, "old 2"));
    QVERIFY(save(hash(2, suffix), custom, "new 2"));
    const QString bingHash = UrlFactory::getTileHash(kFixedProviderType, 1, 0, 5, QString());
    QVERIFY(save(bingHash, kFixedProviderType, "bing"));
    const auto setID = db->createTileSet(QStringLiteral("Custom Set"), custom, 37.0, -122.0, 36.0, -121.0, 5, 5, custom, 1);
    QVERIFY(setID.has_value());

    // And one imported from an earlier version, of a tile that this one has as well
    const auto importedID = db->createTileSet(QStringLiteral("Imported Set"), custom, 37.0, -122.0, 36.0, -121.0, 5, 5, custom, 1);
    QVERIFY(importedID.has_value());
    QVERIFY(db->saveTile(hash(2, QString()), QStringLiteral("png"), "old 2", custom, *importedID));

    // At every start
    const QHash<int, QString> suffixes = {{UrlFactory::cacheIdFromProviderType(custom), suffix}};
    db->adoptTilesWithoutSource(suffixes);
    db->adoptTilesWithoutSource(suffixes);

    const auto image = [&db](const QString& tileHash) {
        const std::unique_ptr<QGCCacheTile> tile = db->getTile(tileHash);
        return tile ? tile->img : QByteArray();
    };
    QCOMPARE(image(hash(1, suffix)), QByteArray("old 1"));
    QCOMPARE(image(hash(2, suffix)), QByteArray("new 2"));
    QVERIFY(image(hash(2, QString())).isEmpty());
    QCOMPARE(db->computeSetTotals(*importedID, false, 1, custom).savedTileCount, 1U);
    QCOMPARE(image(bingHash), QByteArray("bing"));
    const QList<QGCTile> queued = db->getTileDownloadList(*setID, 10);
    QCOMPARE(queued.size(), 1);
    QVERIFY(queued.constFirst().hash.endsWith(suffix));

    // The tile that both have is the imported set's too: it stays when the tiles of the default set go
    for (const TileSetRecord& set : db->getTileSets()) {
        if (set.defaultSet) {
            QVERIFY(db->deleteTileSet(set.setID));
        }
    }
    QVERIFY(image(hash(1, suffix)).isEmpty());
    QCOMPARE(image(hash(2, suffix)), QByteArray("new 2"));
}

void QGCTileCacheDatabaseTest::_testDeleteBingNoTileTiles()
{
    auto db = _createInitializedDB();

    QFile file(QStringLiteral(":/res/BingNoTileBytes.dat"));
    if (!file.open(QFile::ReadOnly)) {
        QSKIP("BingNoTileBytes.dat resource not available");
    }
    const QByteArray noTileBytes = file.readAll();
    file.close();
    QVERIFY(!noTileBytes.isEmpty());

    QVERIFY(db->saveTile(QStringLiteral("bing_notile_1"), QStringLiteral("png"), noTileBytes, kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    quint64 offlineID = 0;
    QVERIFY_NO_FAILURE(_insertTileSet(db.get(), QStringLiteral("Bing offline"), offlineID));
    QVERIFY(db->saveTile(QStringLiteral("offline_gap"), QStringLiteral("png"), noTileBytes, kFixedProviderType, offlineID));
    QVERIFY(db->saveTile(QStringLiteral("normal_tile"), QStringLiteral("png"), QByteArray(50, 'N'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    QVERIFY(db->findTile(QStringLiteral("bing_notile_1")).has_value());
    QVERIFY(db->findTile(QStringLiteral("normal_tile")).has_value());

    QSettings settings;
    settings.remove(QStringLiteral("_deleteBingNoTileTilesDone"));

    db->deleteBingNoTileTiles();

    QVERIFY(!db->findTile(QStringLiteral("bing_notile_1")).has_value());
    QVERIFY(db->findTile(QStringLiteral("offline_gap")).has_value());
    QVERIFY(db->findTile(QStringLiteral("normal_tile")).has_value());
}

void QGCTileCacheDatabaseTest::_testDeleteDefaultSetInvalidatesCache()
{
    auto db = _createInitializedDB();

    const auto defaultID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultID.has_value());

    QVERIFY(db->deleteTileSet(defaultID.value()));

    // After deleting default set, saveTile with kInvalidTileSet should fail gracefully
    // (no default set to link to), not crash or use stale ID
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Default tile set not found in database")));
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Cannot save tile: no valid tile set")));
    QVERIFY(!db->saveTile(QStringLiteral("orphan"), QStringLiteral("png"), QByteArray(10, 'O'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testPruneCacheMultipleBatches()
{
    auto db = _createInitializedDB();

    // Save 200 tiles of 100 bytes each = 20000 bytes total
    for (int i = 0; i < 200; i++) {
        QVERIFY(db->saveTile(QStringLiteral("prune_multi_%1").arg(i), QStringLiteral("png"), QByteArray(100, 'P'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    }

    const TotalsResult before = db->computeTotals();
    QCOMPARE(before.totalCount, static_cast<quint32>(200));

    // Prune 15000 bytes — requires more than one batch of 128
    QVERIFY(db->pruneCache(15000));

    const TotalsResult after = db->computeTotals();
    QVERIFY(after.totalCount < 200);
    QVERIFY(after.totalSize <= 5000);
}

void QGCTileCacheDatabaseTest::_testInitDeletesTilesAndTileSetsOfRetiredProviders()
{
    const QString path = tempFilePath("tiles.db");
    const QString keptHash = QStringLiteral("kept");
    const QString keptSet = QStringLiteral("Field Imagery");
    QStringList retiredHashes;
    QStringList retiredSets;
    {
        QGCTileCacheDatabase db(path);
        QVERIFY(db.init());
        QVERIFY(db.connectDB());
        QVERIFY(db.saveTile(keptHash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(db.createTileSet(keptSet, kFixedProviderType, 47.38, 8.54, 47.37, 8.55, 12, 12, kFixedProviderType, 1).has_value());

        // As a build that still had the provider cached them
        QSqlQuery query(db.database());
        for (const int cacheId : UrlFactory::kRetiredCacheIds) {
            const QString hash = QStringLiteral("retired_%1").arg(cacheId);
            QVERIFY(query.prepare("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, 'png', 'T', 1, ?, 0)"));
            query.addBindValue(hash);
            query.addBindValue(cacheId);
            QVERIFY(query.exec());
            QVERIFY(db.findTile(hash).has_value());
            retiredHashes.append(hash);

            // Its offline tile set, as the elevation of an area was until QGC had its own terrain tiles
            const QString setName = QStringLiteral("Field Elevation %1").arg(cacheId);
            QVERIFY(query.prepare("INSERT INTO TileSets(name, typeStr, type, numTiles) VALUES(?, 'Retired', ?, 1)"));
            query.addBindValue(setName);
            query.addBindValue(cacheId);
            QVERIFY(query.exec());
            retiredSets.append(setName);
        }
    }
    QVERIFY(!retiredHashes.isEmpty());

    const auto tileSetNames = [](QGCTileCacheDatabase& db) {
        QStringList names;
        for (const TileSetRecord& set : db.getTileSets()) {
            if (!set.defaultSet) {
                names.append(set.name);
            }
        }
        return names;
    };

    QGCTileCacheDatabase db(path);
    QVERIFY(db.init());
    QVERIFY(db.connectDB());
    for (const QString& hash : std::as_const(retiredHashes)) {
        QVERIFY2(!db.findTile(hash).has_value(), qPrintable(hash));
    }
    QVERIFY(db.findTile(keptHash).has_value());
    // The sets could never be completed. Their names are kept for telling the user.
    QCOMPARE(tileSetNames(db), QStringList{keptSet});
    QCOMPARE(db.retiredTileSetsDeleted(), retiredSets);
    db.disconnectDB();

    // Only the session that deleted them says so
    QGCTileCacheDatabase reopened(path);
    QVERIFY(reopened.init());
    QVERIFY(reopened.retiredTileSetsDeleted().isEmpty());
}

void QGCTileCacheDatabaseTest::_testSchemaVersionSetOnFreshDB()
{
    auto db = _createInitializedDB();

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA user_version"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), QGCTileCacheDatabase::kSchemaVersion);
}

void QGCTileCacheDatabaseTest::_testSchemaVersionResetsLegacyDB()
{
    const QString path = tempFilePath("legacy.db");

    // Create a legacy database (no user_version set, but has tile data)
    {
        QSqlDatabase legacy = QSqlDatabase::addDatabase("QSQLITE", "legacy_setup");
        legacy.setDatabaseName(path);
        QVERIFY(legacy.open());
        QSqlQuery q(legacy);
        QVERIFY(q.exec(
            "CREATE TABLE Tiles (tileID INTEGER PRIMARY KEY, hash TEXT UNIQUE, format TEXT, tile BLOB, size "
            "INTEGER, type INTEGER, date INTEGER)"));
        QVERIFY(q.exec(
            "CREATE TABLE TileSets (setID INTEGER PRIMARY KEY, name TEXT UNIQUE, typeStr TEXT, topleftLat REAL, "
            "topleftLon REAL, bottomRightLat REAL, bottomRightLon REAL, minZoom INTEGER, maxZoom INTEGER, type "
            "INTEGER, numTiles INTEGER, defaultSet INTEGER, date INTEGER)"));
        QVERIFY(q.exec("CREATE TABLE SetTiles (setID INTEGER, tileID INTEGER)"));
        QVERIFY(q.exec(
            "CREATE TABLE TilesDownload (setID INTEGER, hash TEXT, type INTEGER, x INTEGER, y INTEGER, z "
            "INTEGER, state INTEGER)"));
        QVERIFY(q.exec("INSERT INTO TileSets(name, defaultSet, date) VALUES('Default Tile Set', 1, 0)"));
        QVERIFY(q.exec("INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES('old_hash', 'png', X'AA', 1, 0, 0)"));
        QVERIFY(q.exec("INSERT INTO SetTiles(setID, tileID) VALUES(1, 1)"));
        legacy.close();
    }
    QSqlDatabase::removeDatabase("legacy_setup");

    // Open with the versioned code — should detect legacy and reset
    QGCTileCacheDatabase db(path);
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Legacy database detected \\(no schema version\\)\\. Discarding cached tiles and "
                                                       "rebuilding\\.")));
    QVERIFY(db.init());
    verifyExpectedLogMessage();
    QVERIFY(db.connectDB());

    // Legacy tile data should be gone
    QVERIFY(!db.findTile(QStringLiteral("old_hash")).has_value());

    // Schema version should now be set
    QSqlQuery query(db.database());
    QVERIFY(query.exec("PRAGMA user_version"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), QGCTileCacheDatabase::kSchemaVersion);

    // Default tile set should be recreated
    const auto sets = db.getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
}

void QGCTileCacheDatabaseTest::_testSaveTileTypeStoredAsInteger()
{
    auto db = _createInitializedDB();

    const int expectedCacheId = UrlFactory::cacheIdFromProviderType(kFixedProviderType);
    QVERIFY(expectedCacheId != -1);

    const QString hash = QStringLiteral("type_int_test");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    // Verify the raw DB stores the type as an integer mapId, not a string
    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare("SELECT type FROM Tiles WHERE hash = ?"));
        query.addBindValue(hash);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), expectedCacheId);
    }

    // Verify getTile converts the integer back to the provider name string
    auto tile = db->getTile(hash);
    QVERIFY(tile != nullptr);
    QCOMPARE(tile->type, kFixedProviderType);
}

void QGCTileCacheDatabaseTest::_testCreateTileSetUnknownTypeFails()
{
    auto db = _createInitializedDB();
    const qsizetype setCount = db->getTileSets().size();

    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("provider not found for type:"));
    const auto setID = db->createTileSet(QStringLiteral("Unknown Type Set"), QStringLiteral("Nonexistent"), 37.0, -122.0, 36.99, -121.99, 5, 5, QStringLiteral("Nonexistent"), 1);
    verifyExpectedLogMessage();

    QVERIFY(!setID.has_value());
    QCOMPARE(db->getTileSets().size(), setCount);
}

void QGCTileCacheDatabaseTest::_testCreateTileSetTypeStoredAsInteger()
{
    auto db = _createInitializedDB();

    const int expectedCacheId = UrlFactory::cacheIdFromProviderType(kFixedProviderType);
    QVERIFY(expectedCacheId != -1);

    const auto setID = db->createTileSet(QStringLiteral("TypeInt Set"), QStringLiteral("TestMap"), 37.0, -122.0, 36.0, -121.0, 5, 5, kFixedProviderType, 100);
    QVERIFY(setID.has_value());

    // Verify TileSets.type stores the integer mapId
    const auto sets = db->getTileSets();
    bool found = false;
    for (const auto& rec : sets) {
        if (rec.setID == setID.value()) {
            found = true;
            QCOMPARE(rec.type, expectedCacheId);
            break;
        }
    }
    QVERIFY(found);
}

void QGCTileCacheDatabaseTest::_testSchema()
{
    auto db = _createInitializedDB();
    QVERIFY(db);

    struct Column
    {
        const char* name;
        const char* type;
        bool notNull = false;
        const char* defaultValue = "";
        bool primaryKey = false;
    };

    const QMap<QString, QList<Column>> tables = {
        {QStringLiteral("Tiles"),
         {{"tileID", "INTEGER", true, "", true},
          {"hash", "TEXT", true},
          {"format", "TEXT", true},
          {"tile", "BLOB"},
          {"size", "INTEGER"},
          {"type", "INTEGER"},
          {"date", "INTEGER", false, "0"}}},
        {QStringLiteral("TileSets"),
         {{"setID", "INTEGER", true, "", true},
          {"name", "TEXT", true},
          {"typeStr", "TEXT"},
          {"topleftLat", "REAL", false, "0.0"},
          {"topleftLon", "REAL", false, "0.0"},
          {"bottomRightLat", "REAL", false, "0.0"},
          {"bottomRightLon", "REAL", false, "0.0"},
          {"minZoom", "INTEGER", false, "3"},
          {"maxZoom", "INTEGER", false, "3"},
          {"type", "INTEGER", false, "-1"},
          {"numTiles", "INTEGER", false, "0"},
          {"defaultSet", "INTEGER", false, "0"},
          {"date", "INTEGER", false, "0"}}},
        {QStringLiteral("MissingTiles"), {{"setID", "INTEGER", true, "", true}, {"hash", "TEXT", true, "", true}}},
        {QStringLiteral("SetTiles"), {{"setID", "INTEGER", true}, {"tileID", "INTEGER", true}}},
        {QStringLiteral("TilesDownload"),
         {{"setID", "INTEGER", true}, {"hash", "TEXT", true}, {"type", "INTEGER"}, {"x", "INTEGER"}, {"y", "INTEGER"}, {"z", "INTEGER"}, {"state", "INTEGER", false, "0"}}},
    };

    QSqlQuery query(db->database());
    const auto namesOf = [&query](const QString& select) {
        QStringList names;
        if (query.exec(select)) {
            while (query.next()) {
                names << query.value(0).toString();
            }
        }
        names.sort();
        return names;
    };

    QStringList expectedTables = tables.keys();
    expectedTables << QStringLiteral("DataVersions") << QStringLiteral("TileSetAttributions");
    expectedTables.sort();
    QCOMPARE(namesOf(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")), expectedTables);

    const QStringList expectedIndexes = {
        QStringLiteral("idx_missingtiles_hash"),
        QStringLiteral("idx_settiles_setid"),
        QStringLiteral("idx_settiles_tileid"),
        QStringLiteral("idx_settiles_unique"),
        QStringLiteral("idx_tiles_date"),
        QStringLiteral("idx_tiles_type"),
        QStringLiteral("idx_tilesdownload_setid_hash"),
        QStringLiteral("idx_tilesdownload_setid_state"),
    };
    QCOMPARE(namesOf(QStringLiteral("SELECT name FROM sqlite_master WHERE type='index' AND sql IS NOT NULL")), expectedIndexes);

    const auto describe = [](const QString& name, const QString& type, bool notNull, const QString& defaultValue, bool primaryKey) {
        return QStringLiteral("%1 %2 notNull=%3 default=%4 primaryKey=%5").arg(name, type).arg(notNull).arg(defaultValue).arg(primaryKey);
    };
    for (const auto& [table, columns] : tables.asKeyValueRange()) {
        QStringList expected;
        for (const Column& column : columns) {
            expected << describe(QLatin1String(column.name), QLatin1String(column.type), column.notNull, QLatin1String(column.defaultValue), column.primaryKey);
        }
        QStringList actual;
        QVERIFY(query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)));
        while (query.next()) {
            actual << describe(query.value(1).toString(), query.value(2).toString(), query.value(3).toBool(), query.value(4).toString(), query.value(5).toBool());
        }
        expected.sort();
        actual.sort();
        QVERIFY2(actual == expected, qPrintable(QStringLiteral("%1 has: %2").arg(table, actual.join(QStringLiteral(", ")))));
    }
}

void QGCTileCacheDatabaseTest::_testForeignKeyCascadeDelete()
{
    auto db = _createInitializedDB();
    QVERIFY(db);

    QVERIFY(UrlFactory::getMapIdFromProviderType(kFixedProviderType) != -1);

    const QString hash = QStringLiteral("fk_cascade_hash");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));

    const auto tileID = db->findTile(hash);
    QVERIFY(tileID.has_value());

    const auto setID = db->createTileSet(QStringLiteral("CascadeTestSet"), kFixedProviderType, 10.0, 20.0, 30.0, 40.0, 5, 5, kFixedProviderType, 1);
    QVERIFY(setID.has_value());

    _linkTileToSet(db.get(), tileID.value(), setID.value());

    // Verify the link exists
    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare("SELECT COUNT(*) FROM SetTiles WHERE setID = ?"));
        query.addBindValue(setID.value());
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }

    QVERIFY(db->deleteTileSet(setID.value()));

    // SetTiles rows for the deleted set should be gone (CASCADE)
    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare("SELECT COUNT(*) FROM SetTiles WHERE setID = ?"));
        query.addBindValue(setID.value());
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

    // Tile itself should still exist (linked to default set)
    {
        auto tile = db->getTile(hash);
        QVERIFY(tile != nullptr);
    }
}

void QGCTileCacheDatabaseTest::_testImportMBTiles()
{
    auto db = _createInitializedDB();
    QVERIFY(db);
    const QString path = tempFilePath(QStringLiteral("airfield.mbtiles"));
    const QString png = MBTilesTestFile::imageHex();
    const QString jpeg = MBTilesTestFile::imageHex("JPEG");
    // The third tile is no image, and the last ones are outside the map
    QVERIFY(MBTilesTestFile::create(
        path, QStringLiteral("('format', 'png'), ('bounds', '8.5, 47.3,8.6,47.4')"),
        QStringLiteral("(1, 0, 0, x'%1'), (2, 1, 3, x'%2'), (2, 2, 1, x'CCCC'), (2, 4, 1, x'%1'), (2, 1, -9223372036854775807, x'%1'), (99, 1, 1, x'%1')").arg(png, jpeg)));
    QVERIFY(QGCTileCacheDatabase::isMBTiles(path));
    // A tile cache has a table of tiles as well
    QVERIFY(!QGCTileCacheDatabase::isMBTiles(tempFilePath(QStringLiteral("tiles.db"))));

    QList<int> progress;
    const DatabaseResult result = db->importMBTiles(path, QStringLiteral("airfield"), false, [&progress](int percentage) { progress.append(percentage); });
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(progress.constLast(), 100);

    // Rows count from the north in the cache, and each tile has the format of its image
    const auto first = db->getTile(UrlFactory::getTileHash(kImportedMapType, 0, 1, 1));
    const auto second = db->getTile(UrlFactory::getTileHash(kImportedMapType, 1, 0, 2));
    QVERIFY(first && second);
    QCOMPARE(first->format, QStringLiteral("png"));
    QCOMPARE(first->img, QByteArray::fromHex(png.toLatin1()));
    QCOMPARE(second->format, QStringLiteral("jpg"));
    QCOMPARE(second->img, QByteArray::fromHex(jpeg.toLatin1()));
    QCOMPARE(tileCacheRows(*db, QStringLiteral("SELECT COUNT(*) FROM Tiles WHERE type = 43 AND size = length(tile)")), QStringList{QStringLiteral("2")});
    QCOMPARE(tileCacheRows(*db,
                           QStringLiteral("SELECT name, typeStr, type, topleftLat, topleftLon, bottomRightLat, bottomRightLon, minZoom, maxZoom, numTiles "
                                          "FROM TileSets WHERE defaultSet = 0")),
             QStringList{QStringLiteral("airfield|MBTiles Imported|43|47.4|8.5|47.3|8.6|1|2|2")});
    QCOMPARE(tileCacheRows(*db, QStringLiteral("SELECT COUNT(*) FROM SetTiles")), QStringList{QStringLiteral("2")});
}

void QGCTileCacheDatabaseTest::_overlappingImportedMapsKeepTheirImages_data()
{
    QTest::addColumn<bool>("replace");
    QTest::newRow("merge") << false;
    QTest::newRow("replace") << true;
}

void QGCTileCacheDatabaseTest::_overlappingImportedMapsKeepTheirImages()
{
    QFETCH(bool, replace);
    auto db = _createInitializedDB();
    QVERIFY(db);
    const QString olderPath = tempFilePath(QStringLiteral("older.mbtiles"));
    const QString newerPath = tempFilePath(QStringLiteral("newer.mbtiles"));
    const QString red = MBTilesTestFile::imageHex("PNG", Qt::red);
    const QString blue = MBTilesTestFile::imageHex("PNG", Qt::blue);
    QVERIFY(MBTilesTestFile::create(olderPath, QString(), QStringLiteral("(3, 4, 5, x'%1'), (3, 5, 5, x'%1')").arg(red)));
    // With a view for its tiles, as files that store equal images once have
    QVERIFY(MBTilesTestFile::create(newerPath, QString(), QStringLiteral("(3, 4, 5, x'%1'), (2, 0, 0, x'%1')").arg(blue),
                                    {QStringLiteral("ALTER TABLE tiles RENAME TO images"), QStringLiteral("CREATE VIEW tiles AS SELECT * FROM images")}));
    // The newest map comes first by name, as it will in the list of sets to export.
    const QString older = QStringLiteral("West");
    const QString newer = QStringLiteral("East");
    QVERIFY(db->importMBTiles(olderPath, older, false, nullptr).success);
    QVERIFY(db->importMBTiles(newerPath, newer, false, nullptr).success);
    const QString shared = UrlFactory::getTileHash(kImportedMapType, 4, 2, 3);
    const auto removeSet = [&db](const QString& name) {
        const auto id = db->findTileSetID(name);
        return id && db->deleteTileSet(*id);
    };
    const auto imageAt = [&db](const QString& hash) {
        const auto tile = db->getTile(hash);
        return tile ? QString::fromLatin1(tile->img.toHex().toUpper()) : QString();
    };
    QCOMPARE(imageAt(shared), blue);
    QCOMPARE(imageAt(UrlFactory::getTileHash(kImportedMapType, 5, 2, 3)), red);
    QCOMPARE(imageAt(UrlFactory::getTileHash(kImportedMapType, 0, 3, 2)), blue);
    QCOMPARE(
        tileCacheRows(*db, QStringLiteral("SELECT name, numTiles, (SELECT COUNT(*) FROM SetTiles S WHERE S.setID = T.setID) FROM TileSets T WHERE defaultSet = 0 ORDER BY setID")),
        (QStringList{QStringLiteral("West|2|2"), QStringLiteral("East|2|2")}));

    const QString exported = tempFilePath(QStringLiteral("export.db"));
    QVERIFY(db->exportSets(db->getTileSets(), exported, nullptr).success);
    QVERIFY(removeSet(newer));
    QCOMPARE(imageAt(shared), red);
    QVERIFY(removeSet(older));
    // Occupy an original ID before merging into this cache.
    QVERIFY(db->importMBTiles(newerPath, QStringLiteral("Existing"), false, nullptr).success);
    const auto result = replace ? db->importSetsReplace(exported, nullptr) : db->importSetsMerge(exported, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(imageAt(shared), blue);
    QVERIFY(removeSet(newer));
    QCOMPARE(imageAt(shared), red);
    QVERIFY(removeSet(older));
    QCOMPARE(imageAt(shared), replace ? QString() : blue);
}

void QGCTileCacheDatabaseTest::_testCreditOfAnImportedMapStaysWithItsTileSet_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<bool>("earlierVersion");  // the exported file has no table of the credits

    QTest::newRow("merged") << false << false;
    QTest::newRow("in place of the cache") << true << false;
    QTest::newRow("merged, of an earlier version") << false << true;
    QTest::newRow("in place of the cache, of an earlier version") << true << true;
}

void QGCTileCacheDatabaseTest::_testCreditOfAnImportedMapStaysWithItsTileSet()
{
    QFETCH(bool, replace);
    QFETCH(bool, earlierVersion);

    auto db = _createInitializedDB();
    QVERIFY(db);
    QVERIFY(db->importedAttributions().isEmpty());
    const QString credit = QStringLiteral("<a href=\"https://a.example\">&copy; A</a>");
    const QString path = tempFilePath(QStringLiteral("field.mbtiles"));
    QVERIFY(MBTilesTestFile::create(path, QStringLiteral("('attribution', ' %1 ')").arg(credit), QStringLiteral("(1, 0, 0, x'%1')").arg(MBTilesTestFile::imageHex())));
    // The credit of both sets is named once
    QVERIFY(db->importMBTiles(path, QStringLiteral("field"), false, nullptr).success);
    QVERIFY(db->importMBTiles(path, QStringLiteral("field"), false, nullptr).success);
    QVERIFY(db->findTileSetID(QStringLiteral("field 0001")).has_value());
    QCOMPARE(db->importedAttributions(), QStringList{credit});

    const QString exportPath = tempFilePath(QStringLiteral("export.db"));
    QVERIFY(db->exportSets(db->getTileSets(), exportPath, nullptr).success);
    for (const TileSetRecord& set : db->getTileSets()) {
        if (!set.defaultSet) {
            QCOMPARE(db->importedAttributions(), QStringList{credit});
            QVERIFY(db->deleteTileSet(set.setID));
        }
    }
    QVERIFY(db->importedAttributions().isEmpty());

    if (earlierVersion) {
        const QGCSqlHelper::ScopedConnection file(exportPath, /*readOnly=*/false, QStringLiteral("EarlierVersion"));
        QVERIFY(QSqlQuery(file.database()).exec(QStringLiteral("DROP TABLE TileSetAttributions")));
        QVERIFY(QSqlQuery(file.database()).exec(QStringLiteral("DROP TABLE MissingTiles")));
    }
    const DatabaseResult result = replace ? db->importSetsReplace(exportPath, nullptr) : db->importSetsMerge(exportPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(db->importedAttributions(), earlierVersion ? QStringList() : QStringList{credit});
}

void QGCTileCacheDatabaseTest::_testImportMBTilesWithoutBoundsHasTheAreaOfItsTiles_data()
{
    QTest::addColumn<QString>("bounds");  // west, south, east, north

    QTest::newRow("none") << QString();
    QTest::newRow("an edge that is no number") << QStringLiteral("8.5,nan,8.6,47.4");
    QTest::newRow("west of the west edge") << QStringLiteral("8.6,47.3,8.5,47.4");
    QTest::newRow("beyond the pole") << QStringLiteral("8.5,47.3,8.6,97.4");
    QTest::newRow("three edges") << QStringLiteral("8.5,47.3,8.6");
}

void QGCTileCacheDatabaseTest::_testImportMBTilesWithoutBoundsHasTheAreaOfItsTiles()
{
    QFETCH(QString, bounds);

    auto db = _createInitializedDB();
    QVERIFY(db);
    const QString path = tempFilePath(QStringLiteral("bounds.mbtiles"));
    // The whole world at a coarse zoom, as many files have, does not count
    QVERIFY(MBTilesTestFile::create(path, bounds.isEmpty() ? QString() : QStringLiteral("('bounds', '%1')").arg(bounds),
                                    QStringLiteral("(0, 0, 0, x'%1'), (3, 5, 4, x'%1'), (3, 4, 5, x'%1')").arg(MBTilesTestFile::imageHex())));
    const DatabaseResult result = db->importMBTiles(path, QStringLiteral("bounds"), false, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));

    // Columns 4 and 5 of 8, and the third and fourth row from the north
    const TileSetRecord set = db->getTileSets().constLast();
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(kImportedMapType);
    QCOMPARE(set.topleftLon, 0.);
    QCOMPARE(set.bottomRightLon, 90.);
    QCOMPARE(set.topleftLat, provider->tileY2lat(2, 3));
    QCOMPARE(set.bottomRightLat, provider->tileY2lat(4, 3));
}

void QGCTileCacheDatabaseTest::_testImportMBTilesInPlaceOfTheCache_data()
{
    QTest::addColumn<QString>("metadata");
    QTest::addColumn<QString>("tiles");
    QTest::addColumn<QStringList>("moreSql");
    QTest::addColumn<QString>("error");  // none if the file is imported

    const QString png = QStringLiteral("(1, 0, 0, x'%1')").arg(MBTilesTestFile::imageHex());
    QTest::newRow("images") << QString() << png << QStringList() << QString();
    QTest::newRow("whole numbers stored as text and as fractions")
        << QString() << png
        << QStringList{QStringLiteral("ALTER TABLE tiles RENAME TO images"),
                       QStringLiteral("CREATE VIEW tiles AS SELECT zoom_level || '.0' AS zoom_level, CAST(tile_column AS TEXT) AS tile_column, "
                                      "CAST(tile_row AS REAL) AS tile_row, tile_data FROM images")}
        << QString();
    QTest::newRow("null zoom") << QString() << QStringLiteral("(NULL, 0, 0, x'%1')").arg(MBTilesTestFile::imageHex()) << QStringList() << QStringLiteral("no map tiles");
    QTest::newRow("text column") << QString() << QStringLiteral("(1, 'x', 0, x'%1')").arg(MBTilesTestFile::imageHex()) << QStringList() << QStringLiteral("no map tiles");
    QTest::newRow("fractional row") << QString() << QStringLiteral("(1, 0, 0.5, x'%1')").arg(MBTilesTestFile::imageHex()) << QStringList() << QStringLiteral("no map tiles");
    QTest::newRow("vector tiles") << QStringLiteral("('format', 'pbf')") << QStringLiteral("(1, 0, 0, x'1F8B0800')") << QStringList() << QStringLiteral("vector tiles");
    QTest::newRow("truncated PNG") << QString() << QStringLiteral("(1, 0, 0, x'89504E470D0A1A0A')") << QStringList() << QStringLiteral("no map tiles");
    QTest::newRow("no image") << QString() << QStringLiteral("(1, 0, 0, x'1F8B0800')") << QStringList() << QStringLiteral("no map tiles");
    // The image of its last row cannot be computed: the argument of abs() is the lowest integer there
    QTest::newRow("a file that cannot be read to its end")
        << QString() << png + QStringLiteral(", (1, 1, 1, x'00')")
        << QStringList{QStringLiteral("ALTER TABLE tiles RENAME TO images"),
                       QStringLiteral("CREATE VIEW tiles AS SELECT zoom_level, tile_column, tile_row, "
                                      "CASE WHEN tile_row = 1 THEN abs(-9223372036854775807 - tile_row) ELSE tile_data END AS tile_data FROM images")}
        << QStringLiteral("Error importing");
}

void QGCTileCacheDatabaseTest::_testImportMBTilesInPlaceOfTheCache()
{
    QFETCH(QString, metadata);
    QFETCH(QString, tiles);
    QFETCH(QStringList, moreSql);
    QFETCH(QString, error);

    auto db = _createInitializedDB();
    QVERIFY(db);
    quint64 earlierSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Earlier"), earlierSetID);
    QVERIFY(db->saveTile(QStringLiteral("cached_tile"), QStringLiteral("png"), QByteArray(10, 'C'), kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("earlier_tile"), QStringLiteral("png"), QByteArray(10, 'E'), kFixedProviderType, earlierSetID));
    _insertDownloadRecord(db.get(), earlierSetID, QStringLiteral("earlier_download"), QGCTile::StatePending);
    const auto cacheContent = [&db]() {
        return tileCacheRows(*db,
                             QStringLiteral("SELECT name FROM TileSets UNION ALL SELECT substr(hash, 1, %1) FROM Tiles UNION ALL SELECT hash FROM TilesDownload "
                                            "UNION ALL SELECT 'links ' || COUNT(*) FROM SetTiles")
                                 .arg(UrlFactory::kHashLengthWithoutSource));
    };
    const QStringList contentBefore = cacheContent();

    const QString path = tempFilePath(QStringLiteral("field.mbtiles"));
    QVERIFY(MBTilesTestFile::create(path, metadata, tiles, moreSql));
    const bool unreadable = error.startsWith(QStringLiteral("Error"));
    if (unreadable) {
        expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to import MBTiles")));
    }
    const DatabaseResult result = db->importMBTiles(path, QStringLiteral("field"), true /* replace */, nullptr);
    if (unreadable) {
        verifyExpectedLogMessage();
    }

    QCOMPARE(result.success, error.isEmpty());
    if (result.success) {
        QCOMPARE(cacheContent(),
                 (QStringList{QStringLiteral("Default Tile Set"), QStringLiteral("field"), UrlFactory::getTileHash(kImportedMapType, 0, 1, 1), QStringLiteral("links 1")}));
    } else {
        // What the user chose to replace is not lost to a file that cannot be imported
        QVERIFY2(result.errorString.contains(error), qPrintable(result.errorString));
        QCOMPARE(cacheContent(), contentBefore);
    }
}

UT_REGISTER_TEST(QGCTileCacheDatabaseTest)
