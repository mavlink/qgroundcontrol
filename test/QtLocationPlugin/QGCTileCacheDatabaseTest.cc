#include "QGCTileCacheDatabaseTest.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include "FileFixtures.h"
#include "QGCCacheTile.h"
#include "QGCMapUrlEngine.h"
#include "QGCSqlHelper.h"
#include "QGCTile.h"
#include "QGCTileCacheDatabase.h"
#include "QGCWorkDirectory.h"
#include "TileSetFixtures.h"

static const QString kFixedProviderType = QStringLiteral("Bing Road");

std::unique_ptr<QGCTileCacheDatabase> QGCTileCacheDatabaseTest::_createInitializedDB(QTemporaryDir &tempDir)
{
    auto db = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("tiles.db"));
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

void QGCTileCacheDatabaseTest::_insertDownloadRecord(QGCTileCacheDatabase* db, quint64 setID, const QString& hash,
                                                     int state)
{
    QSqlQuery query(db->database());
    QVERIFY(query.prepare(
        "INSERT OR IGNORE INTO TilesDownload(setID, hash, type, x, y, z, state) VALUES(?, ?, ?, ?, ?, ?, ?)"));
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
    QTemporaryDir tempDir;
    QGCTileCacheDatabase db(tempDir.filePath("tiles.db"));
    QVERIFY(!db.isValid());
    QVERIFY(!db.hasFailed());

    QVERIFY(db.init());
    QVERIFY(db.isValid());
    QVERIFY(!db.hasFailed());
}

void QGCTileCacheDatabaseTest::_testInitWithEmptyPath()
{
    // Expected: critical about missing cache directory
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtCriticalMsg, QRegularExpression("Could not find suitable cache directory"));

    const QString emptyPath;
    QGCTileCacheDatabase db(emptyPath);
    QVERIFY(!db.init());
    verifyExpectedLogMessage();
    QVERIFY(db.hasFailed());
    QVERIFY(!db.isValid());
}

void QGCTileCacheDatabaseTest::_testConnectDisconnect()
{
    QTemporaryDir tempDir;
    QGCTileCacheDatabase db(tempDir.filePath("tiles.db"));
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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
    QCOMPARE(sets[0].name, QStringLiteral("Default Tile Set"));
}

void QGCTileCacheDatabaseTest::_testSaveTileAndGetTile()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QString hash = QStringLiteral("test_hash_1234");
    const QString format = QStringLiteral("png");
    const QByteArray img("fake_tile_data_bytes");
    QVERIFY(UrlFactory::getQtMapIdFromProviderType(kFixedProviderType) != -1);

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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    auto tile = db->getTile(QStringLiteral("nonexistent_hash"));
    QVERIFY(tile == nullptr);
}

void QGCTileCacheDatabaseTest::_testFindTile()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QString hash = QStringLiteral("findme_hash");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const auto id = db->findTile(hash);
    QVERIFY(id.has_value());
    QVERIFY(id.value() != 0);

    const auto missing = db->findTile(QStringLiteral("no_such_hash"));
    QVERIFY(!missing.has_value());
}

void QGCTileCacheDatabaseTest::_testGetTileSetsMultiple()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    quint64 customSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("My Custom Set"), customSetID);
    QVERIFY(customSetID != 0);

    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 2);

    bool foundDefault = false;
    bool foundCustom = false;
    for (const auto& rec : sets) {
        if (rec.defaultSet)
            foundDefault = true;
        if (rec.name == QStringLiteral("My Custom Set"))
            foundCustom = true;
    }
    QVERIFY(foundDefault);
    QVERIFY(foundCustom);
}

void QGCTileCacheDatabaseTest::_testRenameTileSet()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("Original Name"), setID);

    QVERIFY(db->renameTileSet(setID, QStringLiteral("New Name")));

    const auto foundID = db->findTileSetID(QStringLiteral("New Name"));
    QVERIFY(foundID.has_value());
    QCOMPARE(foundID.value(), setID);
}

void QGCTileCacheDatabaseTest::_testFindTileSetID()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const auto foundID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(foundID.has_value());
    QVERIFY(foundID.value() != 0);

    const auto missingID = db->findTileSetID(QStringLiteral("No Such Set"));
    QVERIFY(!missingID.has_value());
}

void QGCTileCacheDatabaseTest::_testDeleteTileSet()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("ToDelete"), setID);
    QCOMPARE(db->getTileSets().size(), 2);

    QVERIFY(db->deleteTileSet(setID));

    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
}

void QGCTileCacheDatabaseTest::_testResetDatabase()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    QVERIFY(db->saveTile(QStringLiteral("h1"), QStringLiteral("png"), QByteArray("d1"), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->findTile(QStringLiteral("h1")).has_value());

    QVERIFY(db->resetDatabase());
    QVERIFY(db->isValid());

    QVERIFY(!db->findTile(QStringLiteral("h1")).has_value());

    const auto sets = db->getTileSets();
    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0].defaultSet);
}

void QGCTileCacheDatabaseTest::_testComputeTotals()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data10(10, 'A');
    const QByteArray data20(20, 'B');
    QVERIFY(db->saveTile(QStringLiteral("ct1"), QStringLiteral("png"), data10, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("ct2"), QStringLiteral("png"), data20, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const TotalsResult totals = db->computeTotals();
    QCOMPARE(totals.totalCount, static_cast<quint32>(2));
    QCOMPARE(totals.totalSize, static_cast<quint64>(30));
    QCOMPARE(totals.defaultCount, static_cast<quint32>(2));
    QCOMPARE(totals.defaultSize, static_cast<quint64>(30));
}

void QGCTileCacheDatabaseTest::_testComputeSetTotalsDefault()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data(15, 'X');
    QVERIFY(db->saveTile(QStringLiteral("sd1"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    const SetTotalsResult result = db->computeSetTotals(defaultSetID.value(), true, 0, kFixedProviderType);
    QCOMPARE(result.savedTileCount, static_cast<quint32>(1));
    QCOMPARE(result.savedTileSize, static_cast<quint64>(15));
}

void QGCTileCacheDatabaseTest::_testPruneCache()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data(100, 'Z');
    QVERIFY(db->saveTile(QStringLiteral("pr1"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("pr2"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    QVERIFY(db->findTile(QStringLiteral("pr1")).has_value());

    QVERIFY(db->pruneCache(200));

    QVERIFY(!db->findTile(QStringLiteral("pr1")).has_value());
    QVERIFY(!db->findTile(QStringLiteral("pr2")).has_value());
}

void QGCTileCacheDatabaseTest::_testUpdateTileDownloadState()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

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

    QVERIFY(db->updateTileDownloadState(defaultSetID.value(), QGCTile::StateComplete, QStringLiteral("dl_hash_1")));

    {
        QSqlQuery query(db->database());
        QVERIFY(query.prepare(QStringLiteral("SELECT COUNT(*) FROM TilesDownload WHERE hash = ?")));
        query.addBindValue(QStringLiteral("dl_hash_1"));
        QVERIFY(query.exec());
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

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

void QGCTileCacheDatabaseTest::_testExportImportReplace_data()
{
    QTest::addColumn<bool>("movable");
    QTest::addColumn<bool>("readOnly");

    QTest::newRow("copied") << false << false;
    QTest::newRow("moved") << true << false;
    // A file from a CD, or one marked read-only: the copy or the move keeps its permissions
    QTest::newRow("copied, read-only file") << false << true;
    QTest::newRow("moved, read-only file") << true << true;
}

void QGCTileCacheDatabaseTest::_testExportImportReplace()
{
    QFETCH(bool, movable);
    QFETCH(bool, readOnly);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data(50, 'E');
    QVERIFY(db->saveTile(QStringLiteral("exp1"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("exp2"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const auto sets = db->getTileSets();
    QVERIFY(!sets.isEmpty());

    TileSetRecord defaultRec = sets[0];
    defaultRec.numTiles = 2;

    const QString exportPath = tempDir.filePath("export.db");
    int lastProgress = 0;
    auto progressCb = [&lastProgress](int p) { lastProgress = p; };

    const DatabaseResult exportResult = db->exportSets({defaultRec}, exportPath, progressCb);
    QVERIFY(exportResult.success);
    QVERIFY(lastProgress > 0);

    db.reset();
    if (readOnly) {
        QVERIFY(QFile::setPermissions(exportPath,
                                      QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
    }

    auto db2 = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("tiles2.db"));
    QVERIFY(db2->init());
    QVERIFY(db2->connectDB());

    QVERIFY(!db2->findTile(QStringLiteral("exp1")).has_value());

    const DatabaseResult importResult = db2->importSetsReplace(exportPath, nullptr, movable);
    QVERIFY2(importResult.success, qPrintable(importResult.errorString));
    // A file the import may move is moved into place, and one it may not is copied
    QCOMPARE(QFile::exists(exportPath), !movable);

    QVERIFY(db2->findTile(QStringLiteral("exp2")).has_value());
    QVERIFY(!QFile::exists(tempDir.filePath("tiles2.db.bak")));
    // The cache can be written, whatever the permissions of the file it came from
    QVERIFY(QFile::permissions(tempDir.filePath("tiles2.db")).testFlag(QFileDevice::WriteOwner));
    _verifyCacheUsable(db2.get(), QStringLiteral("exp1"));
}

void QGCTileCacheDatabaseTest::_verifyCacheUsable(QGCTileCacheDatabase* db, const QString& keptHash)
{
    QVERIFY(db->isValid());
    QVERIFY(db->findTile(keptHash).has_value());
    QVERIFY(db->saveTile(QStringLiteral("after"), QStringLiteral("png"), QByteArray(10, 'A'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->findTile(QStringLiteral("after")).has_value());
}

void QGCTileCacheDatabaseTest::_testImportRefused_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("refusal");

    QTest::newRow("replace, not SQLite") << true << QStringLiteral("text") << QStringLiteral("is not a tile set file");
    QTest::newRow("replace, SQLite without the schema")
        << true << QStringLiteral("other") << QStringLiteral("is not a tile set file");
    QTest::newRow("replace, schema of another version")
        << true << QStringLiteral("version") << QStringLiteral("format of another version");
    QTest::newRow("replace, no file") << true << QStringLiteral("missing") << QStringLiteral("cannot be opened");
    QTest::newRow("merge, not SQLite") << false << QStringLiteral("text") << QStringLiteral("is not a tile set file");
}

void QGCTileCacheDatabaseTest::_testImportRefused()
{
    QFETCH(bool, replace);
    QFETCH(QString, kind);
    QFETCH(QString, refusal);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(50, 'K'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    if (kind == QStringLiteral("text")) {
        QVERIFY(
            TestFixtures::writeFile(importPath, QByteArrayLiteral("not a database, but long enough to have a header")));
    } else if (kind == QStringLiteral("other")) {
        QGCSqlHelper::ScopedConnection other(importPath);
        QVERIFY(other.isValid());
        QSqlQuery query(other.database());
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Other(value INTEGER)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO Other(value) VALUES(1)")));
    } else if (kind == QStringLiteral("version")) {
        // A tile set file of a QGC that had no schema version, whose tiles init() discards
        QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));
        QGCSqlHelper::ScopedConnection legacy(importPath);
        QVERIFY(legacy.isValid());
        QSqlDatabase legacyDB = legacy.database();
        QVERIFY(QGCSqlHelper::setUserVersion(legacyDB, 0));
    }
    const bool hasFile = QFile::exists(importPath);
    QCOMPARE(hasFile, kind != QStringLiteral("missing"));

    // The import is refused before it does anything: it reports no progress
    int progressReports = 0;
    const auto progress = [&progressReports](int) { ++progressReports; };
    const DatabaseResult result = replace ? db->importSetsReplace(importPath, progress, /*movable=*/true)
                                          : db->importSetsMerge(importPath, progress);
    QVERIFY(!result.success);
    QVERIFY2(result.errorString.contains(refusal), qPrintable(result.errorString));
    QCOMPARE(progressReports, 0);
    QCOMPARE(QFile::exists(importPath), hasFile);
    QVERIFY(!QFile::exists(tempDir.filePath(QStringLiteral("tiles.db.bak"))));
    _verifyCacheUsable(db.get(), QStringLiteral("kept"));
}

void QGCTileCacheDatabaseTest::_testImportReplaceFailsHalfway_data()
{
    QTest::addColumn<bool>("movable");
    QTest::addColumn<int>("failAtProgress");

    // The import file is gone when it is to be put in place
    QTest::newRow("copy fails") << false << 10;
    QTest::newRow("move fails") << true << 10;
    // The file put in place cannot be opened as the cache
    QTest::newRow("placed file damaged") << true << 25;
}

void QGCTileCacheDatabaseTest::_testImportReplaceFailsHalfway()
{
    QFETCH(bool, movable);
    QFETCH(int, failAtProgress);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(50, 'K'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));

    const QString cachePath = tempDir.filePath(QStringLiteral("tiles.db"));
    bool failed = false;
    const auto progress = [&](int percent) {
        if ((percent != failAtProgress) || failed) {
            return;
        }
        failed = true;
        if (failAtProgress == 10) {
            (void) QFile::remove(importPath);
        } else {
            (void) TestFixtures::writeFile(cachePath, QByteArrayLiteral("damaged on its way into the cache"));
        }
    };

    const DatabaseResult result = db->importSetsReplace(importPath, progress, movable);
    QVERIFY(failed);
    QVERIFY(!result.success);
    QVERIFY2(result.errorString.contains(QStringLiteral("The tile cache is unchanged")),
             qPrintable(result.errorString));
    QVERIFY(!QFile::exists(cachePath + QStringLiteral(".bak")));
    _verifyCacheUsable(db.get(), QStringLiteral("kept"));
    QVERIFY(!db->findTile(QStringLiteral("imported")).has_value());
}

// A replace import that fails and then cannot put the cache back leaves it in the backup, the only copy of the user's
// tiles, and says where it is. The next start puts it back
void QGCTileCacheDatabaseTest::_testImportReplaceKeepsBackupItCannotPutBack()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(50, 'K'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));

    // A directory takes the place of the import once it is put there: it does not open as the cache, it is not
    // removed as a file is, and the backup cannot be renamed onto it
    const QString cachePath = tempDir.filePath(QStringLiteral("tiles.db"));
    const QString backupPath = cachePath + QStringLiteral(".bak");
    bool blocked = false;
    const auto progress = [&](int percent) {
        if ((percent == 25) && !blocked) {
            blocked = QFile::remove(cachePath) && QDir().mkpath(cachePath + QStringLiteral("/in the way"));
        }
    };

    // What is in the way does not open as the cache
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtCriticalMsg,
                     QRegularExpression(QStringLiteral("Map Cache SQL error \\(open db\\)")));
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Could not put the tile cache back from")));
    const DatabaseResult result = db->importSetsReplace(importPath, progress);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(blocked);
    QVERIFY(!result.success);
    QVERIFY2(
        result.errorString.contains(QStringLiteral("The tile cache could not be put back: it is in ") + backupPath),
        qPrintable(result.errorString));
    QVERIFY(QFile::exists(backupPath));

    db.reset();
    QVERIFY(QDir(cachePath).removeRecursively());
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Put back the tile cache that an import set aside")));
    QGCTileCacheDatabase restarted(cachePath);
    QVERIFY(restarted.init());
    verifyExpectedLogMessage();
    QVERIFY(restarted.connectDB());
    QVERIFY(!QFile::exists(backupPath));
    _verifyCacheUsable(&restarted, QStringLiteral("kept"));
    QVERIFY(!restarted.findTile(QStringLiteral("imported")).has_value());
}

// A crash while a replace import copies its file leaves a part of it beside the cache, under the name the next import
// copies to, which must not fail for it
void QGCTileCacheDatabaseTest::_testImportReplaceAfterInterruptedCopy()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    const QString cachePath = tempDir.filePath(QStringLiteral("tiles.db"));
    QVERIFY(TestFixtures::writeFile(cachePath + QStringLiteral(".import"), "a part of a tile set file"));

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));

    const DatabaseResult result = db->importSetsReplace(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QVERIFY(!QFile::exists(cachePath + QStringLiteral(".import")));
    QVERIFY(!QFile::exists(cachePath + QStringLiteral(".bak")));
    _verifyCacheUsable(db.get(), QStringLiteral("imported"));
}

void QGCTileCacheDatabaseTest::_testImportFromPickedDirectory_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<bool>("readOnly");

    QTest::newRow("replace") << true << false;
    QTest::newRow("merge") << false << false;
    // A write-protected SD card or USB stick, a share or another account's folder
    QTest::newRow("replace, read-only directory") << true << true;
    QTest::newRow("merge, read-only directory") << false << true;
}

void QGCTileCacheDatabaseTest::_testImportFromPickedDirectory()
{
    QFETCH(bool, replace);
    QFETCH(bool, readOnly);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QTemporaryDir pickedDir;
    QVERIFY(pickedDir.isValid());
    const QDir directory(pickedDir.path());
    const QString importPath = directory.filePath(QStringLiteral("picked.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));
    const QStringList pickedFiles = directory.entryList(QDir::Files | QDir::Hidden);
    QCOMPARE(pickedFiles, QStringList{QStringLiteral("picked.qgctiledb")});

    const QFileDevice::Permissions permissions = QFile::permissions(directory.path());
    const auto restorePermissions =
        qScopeGuard([&directory, permissions] { (void) QFile::setPermissions(directory.path(), permissions); });
    if (readOnly) {
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        QFile probe(directory.filePath(QStringLiteral("probe")));
        if (probe.open(QIODevice::WriteOnly)) {
            probe.close();
            (void) probe.remove();
            QSKIP("This system lets the test write to a directory without write permission (root, Windows)");
        }
    }

    const DatabaseResult result =
        replace ? db->importSetsReplace(importPath, nullptr) : db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QVERIFY(db->findTile(QStringLiteral("imported")).has_value());
    // Nothing is written beside the picked file: SQLite reads it as it is
    QCOMPARE(directory.entryList(QDir::Files | QDir::Hidden), pickedFiles);
}

void QGCTileCacheDatabaseTest::_testImportRefusesFileInUse_data()
{
    QTest::addColumn<bool>("replace");
    // The file SQLite keeps beside the tile set file
    QTest::addColumn<QString>("suffix");

    QTest::newRow("replace") << true << QStringLiteral("-wal");
    QTest::newRow("merge") << false << QStringLiteral("-wal");
    QTest::newRow("replace, rollback journal") << true << QStringLiteral("-journal");
}

void QGCTileCacheDatabaseTest::_testImportRefusesFileInUse()
{
    QFETCH(bool, replace);
    QFETCH(QString, suffix);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(50, 'K'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    QTemporaryDir pickedDir;
    QVERIFY(pickedDir.isValid());
    const QString importPath = pickedDir.filePath(QStringLiteral("picked.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));

    // Another program has the file open, and what it wrote last is still in the write-ahead log beside it, which a
    // copy of the file alone would not hold. A rollback journal is what a program that was killed while it wrote left
    std::unique_ptr<QGCSqlHelper::ScopedConnection> writer;
    if (suffix == QStringLiteral("-wal")) {
        writer = std::make_unique<QGCSqlHelper::ScopedConnection>(importPath);
        QVERIFY(writer->isValid());
        QSqlQuery query(writer->database());
        QVERIFY(query.exec(QStringLiteral(
            "INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES('unsaved', 'png', x'00', 1, 0, 0)")));
    } else {
        QVERIFY(TestFixtures::writeFile(importPath + suffix, "pages a program had not committed"));
    }
    QVERIFY(QFileInfo(importPath + suffix).size() > 0);

    const DatabaseResult result =
        replace ? db->importSetsReplace(importPath, nullptr) : db->importSetsMerge(importPath, nullptr);
    QVERIFY(!result.success);
    QVERIFY2(result.errorString.contains(QStringLiteral("picked.qgctiledb") + suffix), qPrintable(result.errorString));
    _verifyCacheUsable(db.get(), QStringLiteral("kept"));
    QVERIFY(!db->findTile(QStringLiteral("imported")).has_value());
}

void QGCTileCacheDatabaseTest::_testImportReplaceKeepsLeftoverBackup_data()
{
    QTest::addColumn<bool>("tileSetFile");

    QTest::newRow("tile set file") << true;
    QTest::newRow("not a tile set file") << false;
}

void QGCTileCacheDatabaseTest::_testImportReplaceKeepsLeftoverBackup()
{
    QFETCH(bool, tileSetFile);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);
    QVERIFY(db->saveTile(QStringLiteral("current"), QStringLiteral("png"), QByteArray(50, 'C'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    // An import that crashed, or could not put the cache back, left the only copy of the user's tiles
    const QString backupPath = tempDir.filePath(QStringLiteral("tiles.db.bak"));
    QVERIFY(TileSetFixtures::writeTileSetFile(backupPath, QStringLiteral("leftover")));
    const QByteArray backup = TestFixtures::readFile(backupPath);

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    QVERIFY(tileSetFile ? TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported"))
                        : TestFixtures::writeFile(importPath, QByteArrayLiteral("not a database")));

    const DatabaseResult result = db->importSetsReplace(importPath, nullptr, /*movable=*/true);
    QVERIFY(!result.success);
    QVERIFY2(result.errorString.contains(backupPath), qPrintable(result.errorString));
    // A running QGC has the cache open: the user's renames would fail on Windows, and go unseen elsewhere
    QVERIFY2(result.errorString.contains(QStringLiteral("close QGroundControl")), qPrintable(result.errorString));
    QCOMPARE(TestFixtures::readFile(backupPath), backup);
    _verifyCacheUsable(db.get(), QStringLiteral("current"));
}

void QGCTileCacheDatabaseTest::_testInitPutsBackupBack_data()
{
    QTest::addColumn<bool>("cacheInPlace");

    // A crash after the cache was set aside, before the import was put in its place
    QTest::newRow("no cache in place") << false;
    // The cache in place may hold tiles of its own: which one the user wants cannot be told
    QTest::newRow("cache in place") << true;
}

void QGCTileCacheDatabaseTest::_testInitPutsBackupBack()
{
    QFETCH(bool, cacheInPlace);

    QTemporaryDir tempDir;
    const QString cachePath = tempDir.filePath(QStringLiteral("tiles.db"));
    const QString backupPath = cachePath + QStringLiteral(".bak");
    const QString setAsidePath = tempDir.filePath(QStringLiteral("set-aside.db"));
    {
        QGCTileCacheDatabase setAside(setAsidePath);
        QVERIFY(setAside.init());
        QVERIFY(setAside.connectDB());
        QVERIFY(setAside.saveTile(QStringLiteral("leftover"), QStringLiteral("png"), QByteArray(50, 'L'),
                                  kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
    }
    if (cacheInPlace) {
        QGCTileCacheDatabase newer(cachePath);
        QVERIFY(newer.init());
        QVERIFY(newer.connectDB());
        QVERIFY(newer.saveTile(QStringLiteral("newer"), QStringLiteral("png"), QByteArray(50, 'N'), kFixedProviderType,
                               QGCTileCacheDatabase::kInvalidTileSet));
    } else {
        expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                         QRegularExpression(QStringLiteral("Put back the tile cache that an import set aside")));
    }
    QVERIFY(QFile::rename(setAsidePath, backupPath));

    QGCTileCacheDatabase db(cachePath);
    QVERIFY(db.init());
    QVERIFY(db.connectDB());
    if (cacheInPlace) {
        QVERIFY(db.findTile(QStringLiteral("newer")).has_value());
        QVERIFY(!db.findTile(QStringLiteral("leftover")).has_value());
        QVERIFY(QFile::exists(backupPath));
    } else {
        verifyExpectedLogMessage();
        QVERIFY(db.findTile(QStringLiteral("leftover")).has_value());
        QVERIFY(!QFile::exists(backupPath));
    }
}

// An archive import that crashed or was killed left what it unpacked beside the cache, which can be gigabytes: it goes
// when the cache starts, not only at the next archive import. One that an import uses, here or in another QGC, stays
void QGCTileCacheDatabaseTest::_testInitRemovesStaleUnpackDirectories()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir cacheDir(tempDir.path());
    const QString stale = QString(QGCTileCacheDatabase::kUnpackDirectoryPrefix) + QStringLiteral("left");
    QVERIFY(cacheDir.mkpath(stale + QStringLiteral("/unpacked")));
    QVERIFY(TestFixtures::writeFile(cacheDir.filePath(stale + QStringLiteral("/unpacked/tiles.qgctiledb")), "tiles"));
    const QGCWorkDirectory used(tempDir.path(), QGCTileCacheDatabase::kUnpackDirectoryPrefix);
    QVERIFY(used.isValid());

    QGCTileCacheDatabase db(cacheDir.filePath(QStringLiteral("tiles.db")));
    QVERIFY(db.init());
    QVERIFY(!QFileInfo::exists(cacheDir.filePath(stale)));
    QVERIFY(QFileInfo(used.path()).isDir());
}

void QGCTileCacheDatabaseTest::_testImmutableFileUri_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<QString>("uri");

    QTest::newRow("plain") << QStringLiteral("/home/pilot/tiles.qgctiledb")
                           << QStringLiteral("file:///home/pilot/tiles.qgctiledb?immutable=1");
    QTest::newRow("space, ?, # and %") << QStringLiteral("/data/a b?c#d%e.db")
                                       << QStringLiteral("file:///data/a%20b%3Fc%23d%25e.db?immutable=1");
    QTest::newRow("what looks encoded or like a parameter")
        << QStringLiteral("/data/%41&immutable=0;x.db")
        << QStringLiteral("file:///data/%2541%26immutable%3D0%3Bx.db?immutable=1");
    QTest::newRow("non-ASCII") << QStringLiteral("/data/Z\u00FCrich \u6771\u4EAC.db")
                               << QStringLiteral("file:///data/Z%C3%BCrich%20%E6%9D%B1%E4%BA%AC.db?immutable=1");
    QTest::newRow("drive") << QStringLiteral("C:/Users/pilot/tiles.db")
                           << QStringLiteral("file:///C:/Users/pilot/tiles.db?immutable=1");
    // A Windows network share: SQLite refuses an authority, so the server stays in the path
    QTest::newRow("UNC") << QStringLiteral("//nas/share/tiles.db")
                         << QStringLiteral("file:////nas/share/tiles.db?immutable=1");
}

void QGCTileCacheDatabaseTest::_testImmutableFileUri()
{
    QFETCH(QString, path);
    QFETCH(QString, uri);

    QCOMPARE(QGCTileCacheDatabase::immutableFileUri(path), uri);
}

void QGCTileCacheDatabaseTest::_testImportFileNameAsUri_data()
{
    QTest::addColumn<QString>("fileName");

    // Windows allows no ? in a file name
#ifdef Q_OS_WIN
    QTest::newRow("#, % and space") << QStringLiteral("pick #1 %41.qgctiledb");
#else
    QTest::newRow("?, #, % and space") << QStringLiteral("pick? #1 %41.qgctiledb");
#endif
}

void QGCTileCacheDatabaseTest::_testImportFileNameAsUri()
{
    QFETCH(QString, fileName);

    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QTemporaryDir pickedDir;
    QVERIFY(pickedDir.isValid());
    const QString importPath = QDir(pickedDir.path()).filePath(fileName);
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));

    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QVERIFY(db->findTile(QStringLiteral("imported")).has_value());
}

void QGCTileCacheDatabaseTest::_testReadOnlyCacheHeals()
{
    // A cache that an import of an earlier build left read-only
    QTemporaryDir tempDir;
    const QString cachePath = tempDir.filePath(QStringLiteral("tiles.db"));
    {
        auto db = _createInitializedDB(tempDir);
        QVERIFY(db);
        QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), QByteArray(50, 'K'), kFixedProviderType,
                             QGCTileCacheDatabase::kInvalidTileSet));
    }
    QVERIFY(QFile::setPermissions(cachePath, QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));

    QGCTileCacheDatabase db(cachePath);
    QVERIFY(db.init());
    QVERIFY(db.connectDB());
    _verifyCacheUsable(&db, QStringLiteral("kept"));

    const QString importPath = tempDir.filePath(QStringLiteral("import.qgctiledb"));
    QVERIFY(TileSetFixtures::writeTileSetFile(importPath, QStringLiteral("imported")));
    const DatabaseResult result = db.importSetsReplace(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QVERIFY(!QFile::exists(cachePath + QStringLiteral(".bak")));
    _verifyCacheUsable(&db, QStringLiteral("imported"));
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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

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
    QTemporaryDir tempDir;
    auto dbSrc = _createInitializedDB(tempDir);

    const QByteArray data(40, 'M');
    QVERIFY(dbSrc->saveTile(QStringLiteral("exp_m1"), QStringLiteral("png"), data, kFixedProviderType,
                            QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(dbSrc->saveTile(QStringLiteral("exp_m2"), QStringLiteral("png"), data, kFixedProviderType,
                            QGCTileCacheDatabase::kInvalidTileSet));

    const auto srcSets = dbSrc->getTileSets();
    QVERIFY(!srcSets.isEmpty());
    TileSetRecord srcRec = srcSets[0];
    srcRec.numTiles = 2;

    const QString exportPath = tempDir.filePath("merge_export.db");
    const DatabaseResult exportResult = dbSrc->exportSets({srcRec}, exportPath, nullptr);
    QVERIFY(exportResult.success);
    dbSrc.reset();

    auto dbTgt = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("merge_target.db"));
    QVERIFY(dbTgt->init());
    QVERIFY(dbTgt->connectDB());

    QVERIFY(dbTgt->saveTile(QStringLiteral("trg_m1"), QStringLiteral("png"), QByteArray(25, 'N'), kFixedProviderType,
                            QGCTileCacheDatabase::kInvalidTileSet));

    int lastProgress = 0;
    auto progressCb = [&lastProgress](int p) { lastProgress = p; };

    const DatabaseResult importResult = dbTgt->importSetsMerge(exportPath, progressCb);
    QVERIFY(importResult.success);
    QVERIFY(lastProgress > 0);

    QVERIFY(dbTgt->findTile(QStringLiteral("trg_m1")).has_value());
    QVERIFY(dbTgt->findTile(QStringLiteral("exp_m1")).has_value());
    QVERIFY(dbTgt->findTile(QStringLiteral("exp_m2")).has_value());
}

void QGCTileCacheDatabaseTest::_testComputeSetTotalsNonDefault()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    quint64 customSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Stats Set"), customSetID);
    QVERIFY(customSetID != 0);

    const QByteArray data20(20, 'A');
    const QByteArray data30(30, 'B');
    QVERIFY(db->saveTile(QStringLiteral("st1"), QStringLiteral("png"), data20, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("st2"), QStringLiteral("png"), data30, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data1(10, 'X');
    const QByteArray data2(10, 'Y');

    QVERIFY(db->saveTile(QStringLiteral("dup_hash"), QStringLiteral("png"), data1, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    const std::optional<quint64> tileID = db->findTile(QStringLiteral("dup_hash"));
    QVERIFY(tileID.has_value());

    // A second save of the hash replaces the body: a cached tile a consumer rejected (treating it
    // as a miss) must not outlive the fetch that corrects it
    QVERIFY(db->saveTile(QStringLiteral("dup_hash"), QStringLiteral("png"), data2, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    auto tile = db->getTile(QStringLiteral("dup_hash"));
    QVERIFY(tile != nullptr);
    QCOMPARE(tile->img, data2);
    // The same row: the sets holding the tile keep it
    QCOMPARE(db->findTile(QStringLiteral("dup_hash")), tileID);
}

void QGCTileCacheDatabaseTest::_testOperationsAfterDisconnect()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    db->disconnectDB();

    const char *categoryPattern = "QtLocationPlugin.QGCTileCacheDatabase";
    const QRegularExpression disconnectedPattern(QStringLiteral("Database not connected"));

    expectLogMessage(categoryPattern, QtWarningMsg, disconnectedPattern);
    QVERIFY(!db->saveTile(QStringLiteral("x"), QStringLiteral("png"), QByteArray("d"), kFixedProviderType,
                          QGCTileCacheDatabase::kInvalidTileSet));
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
    QVERIFY(!db->resetDatabase());
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testPruneCacheCleansSetTiles()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QByteArray data(100, 'P');
    QVERIFY(db->saveTile(QStringLiteral("ps1"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("ps2"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    quint64 setID = 0;
    _insertTileSet(db.get(), QStringLiteral("CleanupSet"), setID);
    QVERIFY(setID != 0);

    QVERIFY(db->saveTile(QStringLiteral("cleanup1"), QStringLiteral("png"), QByteArray(50, 'C'), kFixedProviderType,
                         setID));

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

void QGCTileCacheDatabaseTest::_testUpdateDataVersion()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');
    quint64 offlineSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), offlineSetID);

    // A cache with no tiles of the provider has nothing to discard
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));

    QVERIFY(db->saveTile(QStringLiteral("terrain_default"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));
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
        QVERIFY2(query.value(3).toString().contains(QStringLiteral("idx_tiles_type")),
                 qPrintable(query.value(3).toString()));
    }

    // A reset cache has no tiles, and still knows the version this session saw published: terrain
    // downloaded from here on is of that version, not of whichever one the next session finds
    QVERIFY(db->resetDatabase());
    QVERIFY(db->saveTile(QStringLiteral("terrain_after_reset"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.3")), std::optional<bool>(true));
    QVERIFY(!db->findTile(QStringLiteral("terrain_after_reset")).has_value());

    expectLogMessage("QtLocationPlugin.QGCMapUrlEngine", QtWarningMsg,
                     QRegularExpression(QStringLiteral("provider not found for type")));
    QVERIFY(!db->updateDataVersion(QStringLiteral("No Such Provider"), QStringLiteral("1.0.0")).has_value());
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testUpdateDataVersionKeepsTheTilesWhenTheVersionIsNotWritten()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');
    quint64 offlineSetID = 0;
    _insertTileSet(db.get(), QStringLiteral("Offline"), offlineSetID);
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.0")), std::optional<bool>(false));
    QVERIFY(db->saveTile(QStringLiteral("terrain_default"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("terrain_offline"), QStringLiteral("png"), data, terrain, offlineSetID));

    QSqlQuery query(db->database());
    QVERIFY(
        query.exec(QStringLiteral("CREATE TRIGGER refuse_version BEFORE INSERT ON DataVersions "
                                  "BEGIN SELECT RAISE(ABORT, 'refused'); END")));

    // The tiles are deleted before the version is written: both must be undone together
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to record the data version")));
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

    QTemporaryDir tempDir;
    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(50, 'T');

    auto db = _createInitializedDB(tempDir);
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
            QVERIFY(db->updateTileDownloadState(*setID, QGCTile::StateComplete, tile.hash));
            tilesSaved++;
        }
    }
    // One that has downloaded nothing yet
    const QString emptyName = QStringLiteral("Empty Elevation");
    QVERIFY(db->createTileSet(emptyName, terrain, 45.38, 8.54, 45.37, 8.55, 13, 13, terrain, 1).has_value());
    // A set of another provider
    const QString imageryName = QStringLiteral("Imagery");
    const auto imagerySetID =
        db->createTileSet(imageryName, kFixedProviderType, 47.38, 8.54, 47.37, 8.55, 12, 12, kFixedProviderType, 1);
    QVERIFY(imagerySetID.has_value());
    QVERIFY(db->saveTile(QStringLiteral("imagery"), QStringLiteral("png"), data, kFixedProviderType, *imagerySetID));
    // Terrain in no offline set
    const QString looseHash = UrlFactory::getTileHash(terrain, 1, 1, 5);
    QVERIFY(db->saveTile(looseHash, QStringLiteral("png"), data, terrain, QGCTileCacheDatabase::kInvalidTileSet));
    tilesSaved++;

    if (byReplaceImport) {
        db.reset();
        db = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("tiles2.db"));
        QVERIFY(db->init());
        QVERIFY(db->connectDB());
        const DatabaseResult result = db->importSetsReplace(tempDir.filePath("tiles.db"), nullptr);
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
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM Tiles WHERE type = %1")
                               .arg(UrlFactory::cacheIdFromProviderType(terrain))));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
        // What the deleted sets had left to download went with them
        QVERIFY(query.exec(
            QStringLiteral("SELECT COUNT(*) FROM TilesDownload WHERE setID NOT IN (SELECT setID FROM TileSets)")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

    QVERIFY(db->findTileSetID(imageryName).has_value());
    QVERIFY(db->findTile(QStringLiteral("imagery")).has_value());
}

void QGCTileCacheDatabaseTest::_testInitKeepsTheCacheWhenDataVersionsCannotBeCreated()
{
    QTemporaryDir tempDir;
    {
        auto db = _createInitializedDB(tempDir);
        QVERIFY(db->saveTile(QStringLiteral("imagery"), QStringLiteral("png"), QByteArray(50, 'I'), kFixedProviderType,
                             QGCTileCacheDatabase::kInvalidTileSet));
        // A cache from before the table existed, in which creating it fails: SQLite refuses a
        // table named like an index
        QSqlQuery query(db->database());
        QVERIFY(query.exec(QStringLiteral("DROP TABLE DataVersions")));
        QVERIFY(query.exec(QStringLiteral("CREATE INDEX DataVersions ON Tiles(date)")));
    }

    // A failed init deletes the cache file, with the imagery and offline sets of every provider
    QGCTileCacheDatabase db(tempDir.filePath("tiles.db"));
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("create DataVersions")));
    QVERIFY(db.init());
    verifyExpectedLogMessage();
    QVERIFY(db.connectDB());
    QVERIFY(db.findTile(QStringLiteral("imagery")).has_value());

    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("data version lookup")));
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

    QTemporaryDir tempDir;
    const QString terrain = QStringLiteral("QGC Terrain");
    const QByteArray data(40, 'M');

    QString importPath = tempDir.filePath("other.db");
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        if (!importedVersion.isEmpty()) {
            QCOMPARE(other.updateDataVersion(terrain, importedVersion), std::optional<bool>(false));
        }
        QVERIFY(other.saveTile(QStringLiteral("other_imagery"), QStringLiteral("png"), data, kFixedProviderType,
                               QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), data, terrain,
                               QGCTileCacheDatabase::kInvalidTileSet));
        if (exported) {
            const QString exportPath = tempDir.filePath("export.db");
            QVERIFY(other.exportSets({other.getTileSets().constFirst()}, exportPath, nullptr).success);
            importPath = exportPath;
        } else {
            // An elevation tile set that holds no tiles yet: left out, it is named, not counted
            QVERIFY(other
                        .createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13,
                                       terrain, 1)
                        .has_value());
        }
    }

    auto db = _createInitializedDB(tempDir);
    if (!ownVersion.isEmpty()) {
        QCOMPARE(db->updateDataVersion(terrain, ownVersion), std::optional<bool>(false));
    }
    QVERIFY(db->saveTile(QStringLiteral("own_terrain"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));

    const DatabaseResult result =
        replace ? db->importSetsReplace(importPath, nullptr) : db->importSetsMerge(importPath, nullptr);
    QVERIFY(result.success);

    QVERIFY(db->findTile(QStringLiteral("other_imagery")).has_value());
    QCOMPARE(db->findTile(QStringLiteral("other_terrain")).has_value(), terrainImported);
    // The user is told how much was left out, and which sets, even empty ones
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(terrainImported ? 0 : 1));
    const QStringList expectedSetsLeftOut =
        (terrainImported || exported) ? QStringList() : QStringList{QStringLiteral("Empty Elevation")};
    QCOMPARE(result.setsLeftOut, expectedSetsLeftOut);
    // A merge leaves this cache's own terrain as it was
    QCOMPARE(db->findTile(QStringLiteral("own_terrain")).has_value(), !replace);

    // What this cache knew of the published version outlives the import, be it that it knew
    // none: terrain downloaded next is not taken for the import's version
    QVERIFY(db->saveTile(QStringLiteral("fresh_terrain"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));
    const QString published = ownVersion.isEmpty() ? QStringLiteral("1.0.2") : ownVersion;
    QCOMPARE(db->updateDataVersion(terrain, published), std::optional<bool>(false));
    QVERIFY(db->findTile(QStringLiteral("fresh_terrain")).has_value());
}

void QGCTileCacheDatabaseTest::_testMergeThatOnlyLeavesOutTerrainIsNotAnError()
{
    QTemporaryDir tempDir;
    const QString importPath = tempDir.filePath("other.db");
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), QByteArray(40, 'M'),
                               QStringLiteral("QGC Terrain"), QGCTileCacheDatabase::kInvalidTileSet));
    }

    auto db = _createInitializedDB(tempDir);
    // The count of tiles left out says what happened: "no unique tiles" next to it would not
    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(1));
    QVERIFY(!db->findTile(QStringLiteral("other_terrain")).has_value());
}

void QGCTileCacheDatabaseTest::_testMergeOfAFileWithNoTilesNamesTheElevationSetItLeavesOut()
{
    QTemporaryDir tempDir;
    const QString terrain = QStringLiteral("QGC Terrain");
    const QString importPath = tempDir.filePath("other.db");
    {
        // As an export of an elevation tile set that has downloaded nothing yet
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other
                    .createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13,
                                   terrain, 1)
                    .has_value());
    }

    auto db = _createInitializedDB(tempDir);
    // The name of the set says what happened: "no unique tiles" would not
    const DatabaseResult result = db->importSetsMerge(importPath, nullptr);
    QVERIFY2(result.success, qPrintable(result.errorString));
    QCOMPARE(result.tilesLeftOut, static_cast<quint64>(0));
    QCOMPARE(result.setsLeftOut, QStringList{QStringLiteral("Empty Elevation")});
    QVERIFY(!db->findTileSetID(QStringLiteral("Empty Elevation")).has_value());
}

void QGCTileCacheDatabaseTest::_testReplaceImportThatCannotDropUnknownTerrainKeepsTheCache()
{
    QTemporaryDir tempDir;
    const QByteArray data(40, 'M');

    const QString importPath = tempDir.filePath("other.db");
    {
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        QVERIFY(other.saveTile(QStringLiteral("other_imagery"), QStringLiteral("png"), data, kFixedProviderType,
                               QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("other_terrain"), QStringLiteral("png"), data,
                               QStringLiteral("QGC Terrain"), QGCTileCacheDatabase::kInvalidTileSet));
        QSqlQuery query(other.database());
        QVERIFY(
            query.exec(QStringLiteral("CREATE TRIGGER refuse_delete BEFORE DELETE ON Tiles "
                                      "BEGIN SELECT RAISE(ABORT, 'refused'); END")));
    }

    const QString terrain = QStringLiteral("QGC Terrain");
    auto db = _createInitializedDB(tempDir);
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.1")), std::optional<bool>(false));
    QVERIFY(db->saveTile(QStringLiteral("kept"), QStringLiteral("png"), data, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to delete outdated tiles")));
    const DatabaseResult result = db->importSetsReplace(importPath, nullptr);
    verifyExpectedLogMessage();
    QVERIFY(!result.success);
    QVERIFY2(result.errorString.contains(QStringLiteral("The tile cache is unchanged")),
             qPrintable(result.errorString));

    // Terrain of unknown version that stayed would pass for current at the next version check
    QVERIFY(!db->findTile(QStringLiteral("other_terrain")).has_value());
    QVERIFY(!db->findTile(QStringLiteral("other_imagery")).has_value());
    QVERIFY(!QFile::exists(tempDir.filePath(QStringLiteral("tiles.db.bak"))));
    _verifyCacheUsable(db.get(), QStringLiteral("kept"));

    // The cache still knows the version it saw published: terrain downloaded from here on is of
    // that version
    QVERIFY(db->saveTile(QStringLiteral("fresh_terrain"), QStringLiteral("png"), data, terrain,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QCOMPARE(db->updateDataVersion(terrain, QStringLiteral("1.0.2")), std::optional<bool>(true));
}

void QGCTileCacheDatabaseTest::_testImportSetsMergeDeduplicatesName()
{
    QTemporaryDir tempDir;
    auto dbSrc = _createInitializedDB(tempDir);

    quint64 customSetID = 0;
    _insertTileSet(dbSrc.get(), QStringLiteral("SharedName"), customSetID);
    QVERIFY(customSetID != 0);

    QVERIFY(dbSrc->saveTile(QStringLiteral("dedup_tile1"), QStringLiteral("png"), QByteArray(30, 'D'),
                            kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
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

    const QString exportPath = tempDir.filePath("dedup_export.db");
    const DatabaseResult exportResult = dbSrc->exportSets({customRec}, exportPath, nullptr);
    QVERIFY(exportResult.success);
    dbSrc.reset();

    auto dbTgt = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("dedup_target.db"));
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
        if (rec.name == QStringLiteral("SharedName"))
            foundOriginal = true;
        if (rec.name == QStringLiteral("SharedName 0001"))
            foundDeduped = true;
    }
    QVERIFY(foundOriginal);
    QVERIFY(foundDeduped);
}

void QGCTileCacheDatabaseTest::_testDeduplicatedNameKeepsMarkers()
{
    // A name the user gave may hold what looks like a placeholder
    const QString name = QStringLiteral("Area %1%2");
    QTemporaryDir tempDir;
    const QString exportPath = tempDir.filePath(QStringLiteral("marker_export.db"));
    {
        auto source = _createInitializedDB(tempDir);
        QVERIFY(source);
        quint64 setID = 0;
        _insertTileSet(source.get(), name, setID);
        QVERIFY(source->saveTile(QStringLiteral("marker_tile"), QStringLiteral("png"), QByteArray(30, 'M'),
                                 kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        const auto tileID = source->findTile(QStringLiteral("marker_tile"));
        QVERIFY(tileID.has_value());
        _linkTileToSet(source.get(), tileID.value(), setID);
        TileSetRecord record;
        for (const TileSetRecord& set : source->getTileSets()) {
            if (set.name == name) {
                record = set;
            }
        }
        record.numTiles = 1;
        QVERIFY(source->exportSets({record}, exportPath, nullptr).success);
    }

    QGCTileCacheDatabase target(tempDir.filePath(QStringLiteral("marker_target.db")));
    QVERIFY(target.init());
    QVERIFY(target.connectDB());
    quint64 existingID = 0;
    _insertTileSet(&target, name, existingID);
    QVERIFY(target.importSetsMerge(exportPath, nullptr).success);
    QVERIFY(target.findTileSetID(name + QStringLiteral(" 0001")).has_value());
}

void QGCTileCacheDatabaseTest::_testGetTileDownloadListBatch()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const auto defaultSetID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultSetID.has_value());

    for (int i = 0; i < 10; i++) {
        _insertDownloadRecord(db.get(), defaultSetID.value(), QStringLiteral("batch_dl_%1").arg(i),
                              QGCTile::StatePending);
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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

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
    QTemporaryDir tempDir;
    auto db1 = _createInitializedDB(tempDir);

    const QByteArray data(20, 'L');
    QVERIFY(db1->saveTile(QStringLiteral("linger1"), QStringLiteral("png"), data, kFixedProviderType,
                          QGCTileCacheDatabase::kInvalidTileSet));

    const auto sets = db1->getTileSets();
    QVERIFY(!sets.isEmpty());
    TileSetRecord rec = sets[0];
    rec.numTiles = 1;

    const QString exportPath = tempDir.filePath("linger_export.db");

    const DatabaseResult exp1 = db1->exportSets({rec}, exportPath, nullptr);
    QVERIFY(exp1.success);

    const DatabaseResult exp2 = db1->exportSets({rec}, exportPath, nullptr);
    QVERIFY(exp2.success);

    auto db2 = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("linger_db2.db"));
    QVERIFY(db2->init());
    QVERIFY(db2->connectDB());
    const DatabaseResult imp1 = db2->importSetsMerge(exportPath, nullptr);
    QVERIFY(imp1.success);

    auto db3 = std::make_unique<QGCTileCacheDatabase>(tempDir.filePath("linger_db3.db"));
    QVERIFY(db3->init());
    QVERIFY(db3->connectDB());
    const DatabaseResult imp2 = db3->importSetsMerge(exportPath, nullptr);
    QVERIFY(imp2.success);
}

void QGCTileCacheDatabaseTest::_testCreateTileSet()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    QVERIFY(UrlFactory::getQtMapIdFromProviderType(kFixedProviderType) != -1);

    const auto setID = db->createTileSet(QStringLiteral("Test Set"), QStringLiteral("TestMap"), 37.0, -122.0, 36.0,
                                         -121.0, 5, 5, kFixedProviderType, 100);

    QVERIFY(setID.has_value());
    QVERIFY(setID.value() != 0);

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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    // An offline terrain set starts at zoom 0, which has one tile. East of Greenwich and south of
    // the equator, as here near Sydney, the tile of zoom 1 is another one.
    const QString terrain = QStringLiteral("QGC Terrain");
    const auto setID =
        db->createTileSet(QStringLiteral("Sydney Elevation"), terrain, -33.9, 151.2, -33.91, 151.21, 0, 1, terrain, 2);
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

void QGCTileCacheDatabaseTest::_testDeleteBingNoTileTiles()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    QFile file(QStringLiteral(":/res/BingNoTileBytes.dat"));
    if (!file.open(QFile::ReadOnly)) {
        QSKIP("BingNoTileBytes.dat resource not available");
    }
    const QByteArray noTileBytes = file.readAll();
    file.close();
    QVERIFY(!noTileBytes.isEmpty());

    QVERIFY(db->saveTile(QStringLiteral("bing_notile_1"), QStringLiteral("png"), noTileBytes, kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));
    QVERIFY(db->saveTile(QStringLiteral("normal_tile"), QStringLiteral("png"), QByteArray(50, 'N'), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

    QVERIFY(db->findTile(QStringLiteral("bing_notile_1")).has_value());
    QVERIFY(db->findTile(QStringLiteral("normal_tile")).has_value());

    QSettings settings;
    settings.remove(QStringLiteral("_deleteBingNoTileTilesDone"));

    db->deleteBingNoTileTiles();

    QVERIFY(!db->findTile(QStringLiteral("bing_notile_1")).has_value());
    QVERIFY(db->findTile(QStringLiteral("normal_tile")).has_value());
}

void QGCTileCacheDatabaseTest::_testDeleteDefaultSetInvalidatesCache()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const auto defaultID = db->findTileSetID(QStringLiteral("Default Tile Set"));
    QVERIFY(defaultID.has_value());

    QVERIFY(db->deleteTileSet(defaultID.value()));

    // After deleting default set, saveTile with kInvalidTileSet should fail gracefully
    // (no default set to link to), not crash or use stale ID
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Default tile set not found in database")));
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Cannot save tile: no valid tile set")));
    QVERIFY(!db->saveTile(QStringLiteral("orphan"), QStringLiteral("png"), QByteArray(10, 'O'), kFixedProviderType,
                          QGCTileCacheDatabase::kInvalidTileSet));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void QGCTileCacheDatabaseTest::_testPruneCacheMultipleBatches()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    // Save 200 tiles of 100 bytes each = 20000 bytes total
    for (int i = 0; i < 200; i++) {
        QVERIFY(db->saveTile(QStringLiteral("prune_multi_%1").arg(i), QStringLiteral("png"), QByteArray(100, 'P'),
                             kFixedProviderType, QGCTileCacheDatabase::kInvalidTileSet));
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
    QTemporaryDir tempDir;
    const QString path = tempDir.filePath("tiles.db");
    const QString keptHash = QStringLiteral("kept");
    const QString keptSet = QStringLiteral("Field Imagery");
    QStringList retiredHashes;
    QStringList retiredSets;
    {
        QGCTileCacheDatabase db(path);
        QVERIFY(db.init());
        QVERIFY(db.connectDB());
        QVERIFY(db.saveTile(keptHash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType,
                            QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(db.createTileSet(keptSet, kFixedProviderType, 47.38, 8.54, 47.37, 8.55, 12, 12, kFixedProviderType, 1)
                    .has_value());

        // As a build that still had the provider cached them
        QSqlQuery query(db.database());
        for (const int cacheId : UrlFactory::kRetiredCacheIds) {
            const QString hash = QStringLiteral("retired_%1").arg(cacheId);
            QVERIFY(query.prepare(
                "INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES(?, 'png', 'T', 1, ?, 0)"));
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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA user_version"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), QGCTileCacheDatabase::kSchemaVersion);
}

void QGCTileCacheDatabaseTest::_testSchemaVersionResetsLegacyDB()
{
    QTemporaryDir tempDir;
    const QString path = tempDir.filePath("legacy.db");

    // Create a legacy database (no user_version set, but has tile data)
    {
        QSqlDatabase legacy = QSqlDatabase::addDatabase("QSQLITE", "legacy_setup");
        legacy.setDatabaseName(path);
        QVERIFY(legacy.open());
        QSqlQuery q(legacy);
        QVERIFY(
            q.exec("CREATE TABLE Tiles (tileID INTEGER PRIMARY KEY, hash TEXT UNIQUE, format TEXT, tile BLOB, size "
                   "INTEGER, type INTEGER, date INTEGER)"));
        QVERIFY(
            q.exec("CREATE TABLE TileSets (setID INTEGER PRIMARY KEY, name TEXT UNIQUE, typeStr TEXT, topleftLat REAL, "
                   "topleftLon REAL, bottomRightLat REAL, bottomRightLon REAL, minZoom INTEGER, maxZoom INTEGER, type "
                   "INTEGER, numTiles INTEGER, defaultSet INTEGER, date INTEGER)"));
        QVERIFY(q.exec("CREATE TABLE SetTiles (setID INTEGER, tileID INTEGER)"));
        QVERIFY(
            q.exec("CREATE TABLE TilesDownload (setID INTEGER, hash TEXT, type INTEGER, x INTEGER, y INTEGER, z "
                   "INTEGER, state INTEGER)"));
        QVERIFY(q.exec("INSERT INTO TileSets(name, defaultSet, date) VALUES('Default Tile Set', 1, 0)"));
        QVERIFY(q.exec(
            "INSERT INTO Tiles(hash, format, tile, size, type, date) VALUES('old_hash', 'png', X'AA', 1, 0, 0)"));
        QVERIFY(q.exec("INSERT INTO SetTiles(setID, tileID) VALUES(1, 1)"));
        legacy.close();
    }
    QSqlDatabase::removeDatabase("legacy_setup");

    // Open with the versioned code — should detect legacy and reset
    QGCTileCacheDatabase db(path);
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Legacy database detected \\(no schema version\\)\\. Discarding cached tiles and "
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
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const int expectedCacheId = UrlFactory::cacheIdFromProviderType(kFixedProviderType);
    QVERIFY(expectedCacheId != -1);

    const QString hash = QStringLiteral("type_int_test");
    QVERIFY(db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType,
                         QGCTileCacheDatabase::kInvalidTileSet));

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

void QGCTileCacheDatabaseTest::_testCreateTileSetTypeStoredAsInteger()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);

    const int expectedCacheId = UrlFactory::cacheIdFromProviderType(kFixedProviderType);
    QVERIFY(expectedCacheId != -1);

    const auto setID = db->createTileSet(QStringLiteral("TypeInt Set"), QStringLiteral("TestMap"), 37.0, -122.0, 36.0,
                                         -121.0, 5, 5, kFixedProviderType, 100);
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

void QGCTileCacheDatabaseTest::_testTablesExist()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name"));

    QStringList tables;
    while (query.next()) {
        tables << query.value(0).toString();
    }

    const QStringList expected = {
        QStringLiteral("DataVersions"),  QStringLiteral("SetTiles"), QStringLiteral("Tiles"),
        QStringLiteral("TilesDownload"), QStringLiteral("TileSets"),
    };
    QCOMPARE(tables.size(), expected.size());
    for (const auto& name : expected) {
        QVERIFY2(tables.contains(name), qPrintable(QStringLiteral("Missing table: %1").arg(name)));
    }
}

void QGCTileCacheDatabaseTest::_testTilesTableColumns()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA table_info(Tiles)"));

    struct ColInfo
    {
        QString name;
        QString type;
        bool notnull;
        QString dflt;
        bool pk;
    };

    QList<ColInfo> cols;
    while (query.next()) {
        cols.append({query.value(1).toString(), query.value(2).toString(), query.value(3).toBool(),
                     query.value(4).toString(), query.value(5).toBool()});
    }

    QCOMPARE(cols.size(), 7);

    auto findCol = [&](const QString& name) -> const ColInfo* {
        for (const auto& c : cols) {
            if (c.name == name)
                return &c;
        }
        return nullptr;
    };

    const ColInfo* c = findCol(QStringLiteral("tileID"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QVERIFY(c->pk);
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("hash"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("TEXT"));
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("format"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("TEXT"));
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("tile"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("BLOB"));

    c = findCol(QStringLiteral("size"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("type"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("date"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("0"));
}

void QGCTileCacheDatabaseTest::_testTileSetsTableColumns()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA table_info(TileSets)"));

    struct ColInfo
    {
        QString name;
        QString type;
        bool notnull;
        QString dflt;
        bool pk;
    };

    QList<ColInfo> cols;
    while (query.next()) {
        cols.append({query.value(1).toString(), query.value(2).toString(), query.value(3).toBool(),
                     query.value(4).toString(), query.value(5).toBool()});
    }

    QCOMPARE(cols.size(), 13);

    auto findCol = [&](const QString& name) -> const ColInfo* {
        for (const auto& c : cols) {
            if (c.name == name)
                return &c;
        }
        return nullptr;
    };

    const ColInfo* c = findCol(QStringLiteral("setID"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QVERIFY(c->pk);
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("name"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("TEXT"));
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("typeStr"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("TEXT"));

    c = findCol(QStringLiteral("topleftLat"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("REAL"));
    QCOMPARE(c->dflt, QStringLiteral("0.0"));

    c = findCol(QStringLiteral("topleftLon"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("REAL"));
    QCOMPARE(c->dflt, QStringLiteral("0.0"));

    c = findCol(QStringLiteral("bottomRightLat"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("REAL"));
    QCOMPARE(c->dflt, QStringLiteral("0.0"));

    c = findCol(QStringLiteral("bottomRightLon"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("REAL"));
    QCOMPARE(c->dflt, QStringLiteral("0.0"));

    c = findCol(QStringLiteral("minZoom"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("3"));

    c = findCol(QStringLiteral("maxZoom"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("3"));

    c = findCol(QStringLiteral("type"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("-1"));

    c = findCol(QStringLiteral("numTiles"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("0"));

    c = findCol(QStringLiteral("defaultSet"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("0"));

    c = findCol(QStringLiteral("date"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("0"));
}

void QGCTileCacheDatabaseTest::_testSetTilesTableColumns()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA table_info(SetTiles)"));

    struct ColInfo
    {
        QString name;
        QString type;
        bool notnull;
    };

    QList<ColInfo> cols;
    while (query.next()) {
        cols.append({query.value(1).toString(), query.value(2).toString(), query.value(3).toBool()});
    }

    QCOMPARE(cols.size(), 2);

    QCOMPARE(cols[0].name, QStringLiteral("setID"));
    QCOMPARE(cols[0].type, QStringLiteral("INTEGER"));
    QVERIFY(cols[0].notnull);

    QCOMPARE(cols[1].name, QStringLiteral("tileID"));
    QCOMPARE(cols[1].type, QStringLiteral("INTEGER"));
    QVERIFY(cols[1].notnull);
}

void QGCTileCacheDatabaseTest::_testTilesDownloadTableColumns()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("PRAGMA table_info(TilesDownload)"));

    struct ColInfo
    {
        QString name;
        QString type;
        bool notnull;
        QString dflt;
    };

    QList<ColInfo> cols;
    while (query.next()) {
        cols.append(
            {query.value(1).toString(), query.value(2).toString(), query.value(3).toBool(), query.value(4).toString()});
    }

    QCOMPARE(cols.size(), 7);

    auto findCol = [&](const QString& name) -> const ColInfo* {
        for (const auto& c : cols) {
            if (c.name == name)
                return &c;
        }
        return nullptr;
    };

    const ColInfo* c = findCol(QStringLiteral("setID"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("hash"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("TEXT"));
    QVERIFY(c->notnull);

    c = findCol(QStringLiteral("type"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("x"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("y"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("z"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));

    c = findCol(QStringLiteral("state"));
    QVERIFY(c);
    QCOMPARE(c->type, QStringLiteral("INTEGER"));
    QCOMPARE(c->dflt, QStringLiteral("0"));
}

void QGCTileCacheDatabaseTest::_testIndexesExist()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QSqlQuery query(db->database());
    QVERIFY(query.exec("SELECT name FROM sqlite_master WHERE type='index' AND sql IS NOT NULL ORDER BY name"));

    QStringList indexes;
    while (query.next()) {
        indexes << query.value(0).toString();
    }

    const QStringList expected = {
        QStringLiteral("idx_settiles_setid"),
        QStringLiteral("idx_settiles_tileid"),
        QStringLiteral("idx_settiles_unique"),
        QStringLiteral("idx_tiles_date"),
        QStringLiteral("idx_tiles_type"),
        QStringLiteral("idx_tilesdownload_setid_hash"),
        QStringLiteral("idx_tilesdownload_setid_state"),
    };

    QCOMPARE(indexes.size(), expected.size());
    for (const auto& name : expected) {
        QVERIFY2(indexes.contains(name), qPrintable(QStringLiteral("Missing index: %1").arg(name)));
    }
}

void QGCTileCacheDatabaseTest::_testForeignKeyCascadeDelete()
{
    QTemporaryDir tempDir;
    auto db = _createInitializedDB(tempDir);
    QVERIFY(db);

    QVERIFY(UrlFactory::getQtMapIdFromProviderType(kFixedProviderType) != -1);

    const QString hash = QStringLiteral("fk_cascade_hash");
    QVERIFY(
        db->saveTile(hash, QStringLiteral("png"), QByteArray("data"), kFixedProviderType,
                     QGCTileCacheDatabase::kInvalidTileSet));

    const auto tileID = db->findTile(hash);
    QVERIFY(tileID.has_value());

    const auto setID = db->createTileSet(QStringLiteral("CascadeTestSet"), kFixedProviderType, 10.0, 20.0, 30.0,
                                         40.0, 5, 5, kFixedProviderType, 1);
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

UT_REGISTER_TEST(QGCTileCacheDatabaseTest, TestLabel::Unit)
