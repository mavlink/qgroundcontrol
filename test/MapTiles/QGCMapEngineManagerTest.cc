#include "QGCMapEngineManagerTest.h"

#include <memory>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QStandardPaths>
#include <QtCore/QUuid>
#include <QtTest/QSignalSpy>

#include "ArchiveFixtures.h"
#include "ElevationMapProvider.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "Fixtures/CannedNetwork.h"
#include "FlightMapSettings.h"
#include "MBTilesTestFile.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileCacheDatabase.h"
#include "QmlObjectListModel.h"
#include "ScriptedTerrainDataMonitor.h"
#include "SettingsManager.h"
#include "UnitTest.h"
#include "UnitTestTileGenerator.h"

namespace {

using UnitTestTileGenerator::waitForTileCache;

/// An offline terrain tile set of a small area in the tile cache, with its tiles left to download.
/// Null if the cache did not create it.
QGCCachedTileSet* createTerrainTileSet(double longitude)
{
    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    QGCCachedTileSet* const tileSet = new QGCCachedTileSet(QStringLiteral("Manager Test ") + QString::number(longitude));
    tileSet->setMapTypeStr(terrain);
    tileSet->setType(terrain);
    tileSet->setTopleftLat(10.021);
    tileSet->setTopleftLon(longitude);
    tileSet->setBottomRightLat(10.02);
    tileSet->setBottomRightLon(longitude + 0.001);
    tileSet->setMinZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setMaxZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setTotalTileCount(1);

    bool saved = false;
    QObject receiver;
    QGCCreateTileSetTask* const task = new QGCCreateTileSetTask(tileSet);
    (void) QObject::connect(task, &QGCCreateTileSetTask::tileSetSaved, &receiver, [&saved]() { saved = true; });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();  // deletes the tile set it did not save
        return nullptr;
    }
    // Until it is saved, the tile set is the task's to delete
    return UnitTest::waitForCondition([&saved]() { return saved; }, TestTimeout::mediumMs(), QStringLiteral("tile set saved")) ? tileSet : nullptr;
}

/// The object a manager lists for a tile set, null if it lists none
QGCCachedTileSet* listedTileSet(QGCMapEngineManager& manager, quint64 setID)
{
    for (int i = 0; i < manager.tileSets()->count(); i++) {
        QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager.tileSets()->get(i));
        if (tileSet && (tileSet->id() == setID)) {
            return tileSet;
        }
    }
    return nullptr;
}

/// Deletes tile sets made by createTerrainTileSet, from the tile cache too
void deleteTerrainTileSets(const QList<QGCCachedTileSet*>& tileSets)
{
    for (QGCCachedTileSet* const tileSet : tileSets) {
        if (tileSet) {
            (void) getQGCMapEngine()->addTask(new QGCDeleteTileSetTask(tileSet->id()));
            delete tileSet;
        }
    }
}

/// Deletes the tile sets a manager loaded, which nothing else does, once the last one has arrived
void deleteLoadedTileSets(QGCMapEngineManager& manager)
{
    waitForTileCache();
    manager.tileSets()->clearAndDeleteContents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

}  // namespace

// The page would otherwise offer no other import
void QGCMapEngineManagerTest::_importWithoutTileCacheEnds()
{
    UnitTestTileGenerator::shutdownMapEngine();
    const auto restart = qScopeGuard([]() { UnitTestTileGenerator::initMapEngine(); });
    QGCMapEngineManager manager;
    QVERIFY(!manager.importSets(tempFilePath(QStringLiteral("tiles.db"))));
    QCOMPARE(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone);
    QVERIFY(manager.errorMessage().contains(QStringLiteral("not available")));
}

void QGCMapEngineManagerTest::_importArchiveRejectsInvalidInput()
{
    QGCMapEngineManager manager;

    QVERIFY(!manager.importArchive(QString()));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("No archive path specified")));

    QVERIFY(!manager.importArchive(QStringLiteral("/nonexistent/archive.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Archive file not found")));

    const QString plainFile = tempFilePath(QStringLiteral("qgc_map_manager_plain.txt"));
    QFile file(plainFile);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("not an archive");
    file.close();

    QVERIFY(!manager.importArchive(plainFile));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Not a supported archive format")));

    QFile::remove(plainFile);
}

void QGCMapEngineManagerTest::_importArchiveRejectsWhenAlreadyImporting()
{
    QGCMapEngineManager manager;
    manager.setImportAction(QGCMapEngineManager::ImportAction::ActionImporting);

    QVERIFY(!manager.importArchive(QStringLiteral(":/unittest/manifest.json.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Import already in progress")));
    QVERIFY(!manager.importSets(QStringLiteral(":/unittest/manifest.json.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("is in progress")));
    QCOMPARE(manager.importAction(), QGCMapEngineManager::ImportAction::ActionImporting);
}

void QGCMapEngineManagerTest::_importArchive_data()
{
    QTest::addColumn<QStringList>("entryNames");
    QTest::addColumn<bool>("hasTile");
    QTest::addColumn<QString>("error");

    const QString noError;
    QTest::newRow("export") << QStringList{"tiles.qgctiledb"} << true << noError;
    QTest::newRow("other suffix") << QStringList{"TILES.DB"} << true << noError;
    QTest::newRow("made by macOS, beside other files") << QStringList{"sets/tiles.qgctiledb", "__MACOSX/sets/._tiles.qgctiledb", "sets/readme.txt"} << true << noError;
    QTest::newRow("database without tiles") << QStringList{"tiles.qgctiledb"} << false << "No unique tiles in imported database";
    QTest::newRow("two databases") << QStringList{"a.qgctiledb", "b.qgctiledb"} << true << "more than one tile database";
    QTest::newRow("name that Windows cannot write") << QStringList{"Area: north.qgctiledb"} << true << "skipped because of its name";
    QTest::newRow("no database") << QStringList{"readme.txt"} << true << "No tile database found in archive";
}

void QGCMapEngineManagerTest::_importArchive()
{
    QFETCH(QStringList, entryNames);
    QFETCH(bool, hasTile);
    QFETCH(QString, error);

    const QString databasePath = tempFilePath(QStringLiteral("tiles.db"));
    {
        QGCTileCacheDatabase other(databasePath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        if (hasTile) {
            // Not a tile that an earlier import has left in the cache: that is no unique tile
            const QString hash = QUuid::createUuid().toString(QUuid::Id128);
            QVERIFY(other.saveTile(hash, QStringLiteral("png"), QByteArray(40, 'M'), QStringLiteral("Bing Road"), QGCTileCacheDatabase::kInvalidTileSet));
        }
    }
    QList<ArchiveFixtures::ZipEntry> entries;
    for (const QString& name : std::as_const(entryNames)) {
        entries.append({.name = name.toUtf8(), .data = TestFixtures::readFile(databasePath)});
    }
    const QString archivePath = writeTempFile(QStringLiteral("tiles.zip"), ArchiveFixtures::makeZip(entries));
    const auto extractionDirs = []() { return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).entryList({QStringLiteral("qgc_tiles_*")}, QDir::Dirs); };
    const QStringList before = extractionDirs();

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    if (!hasTile) {
        expectLogMessage("MapTiles.QGCMapEngineManager", QtWarningMsg, QRegularExpression(error));
    }
    const bool skipped = error.startsWith(QStringLiteral("skipped"));
    if (skipped) {
        expectLogMessage("Utilities.LibArchive", QtWarningMsg, QRegularExpression(QStringLiteral("Skipping entry whose name")));
    }
    QVERIFY(manager.importSets(archivePath));
    QCOMPARE(extractionDirs().size(), before.size() + 1);

    // Also after a failure: until then the page offers no other import
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    if (!hasTile || skipped) {
        verifyExpectedLogMessage();
    }
    QVERIFY2(error.isEmpty() ? manager.errorMessage().isEmpty() : manager.errorMessage().contains(error), qPrintable(manager.errorMessage()));
    QTRY_COMPARE_WITH_TIMEOUT(extractionDirs(), before, TestTimeout::mediumMs());
}

void QGCMapEngineManagerTest::_failedImportOrExportEnds_data()
{
    QTest::addColumn<bool>("isExport");

    QTest::newRow("import") << false;
    QTest::newRow("export") << true;
}

// Until it ends, the page offers no other import or export
void QGCMapEngineManagerTest::_failedImportOrExportEnds()
{
    QFETCH(bool, isExport);

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    manager.loadTileSets();
    waitForTileCache();
    manager.selectAll();

    const QString path = tempFilePath(QStringLiteral("missing/tiles.db"));
    if (isExport) {
        expectLogMessage("MapTiles.QGCTileCacheDatabase", QtCriticalMsg, QRegularExpression(QStringLiteral("create export database")));
    }
    expectLogMessage("MapTiles.QGCMapEngineManager", QtWarningMsg, QRegularExpression(isExport ? "Error opening export database" : "Error opening import database"));
    QVERIFY(isExport ? manager.exportSets(path) : manager.importSets(path));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    if (isExport) {
        verifyExpectedLogMessage();
    }
    verifyExpectedLogMessage();
    QVERIFY(!manager.errorMessage().isEmpty());
}

void QGCMapEngineManagerTest::_exportAddsMissingExtension_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("exportedName");

    QTest::newRow("no extension") << "world" << "world.qgctiledb";
    QTest::newRow("another extension") << "world.v2" << "world.v2.qgctiledb";
    QTest::newRow("extension") << "world.qgctiledb" << "world.qgctiledb";
    QTest::newRow("extension in capitals") << "WORLD.QGCTILEDB" << "WORLD.QGCTILEDB";
}

void QGCMapEngineManagerTest::_exportAddsMissingExtension()
{
    QFETCH(QString, name);
    QFETCH(QString, exportedName);

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    manager.loadTileSets();
    waitForTileCache();
    manager.selectAll();

    const QDir dir(tempFilePath(QStringLiteral("export")));
    QVERIFY(dir.mkpath(QStringLiteral(".")));
    QVERIFY(manager.exportSets(dir.filePath(name)));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));
    QCOMPARE(dir.entryList(QDir::Files), QStringList{exportedName});

    // Only a file that the user named is replaced
    const QByteArray other("another export");
    QVERIFY(TestFixtures::writeFile(dir.filePath(exportedName), other));
    const bool named = (name == exportedName);
    const QSignalSpy errors(&manager, &QGCMapEngineManager::errorMessageChanged);
    QCOMPARE(manager.exportSets(dir.filePath(name)), named);
    if (named) {
        QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    } else {
        QVERIFY2(manager.errorMessage().contains(QStringLiteral("already exists")), qPrintable(manager.errorMessage()));
        // The dialog opens on the signal, also for the same error again
        QVERIFY(!manager.exportSets(dir.filePath(name)));
        QCOMPARE(errors.count(), 2);
    }
    QCOMPARE(TestFixtures::readFile(dir.filePath(exportedName)) == other, !named);
}

void QGCMapEngineManagerTest::_importTellsTheUserOfTerrainItLeftOut()
{
    const QString importPath = tempFilePath(QStringLiteral("other.db"));
    {
        // Another cache's terrain, of a data version its file does not record
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        const QByteArray data(40, 'M');
        QVERIFY(other.saveTile(QStringLiteral("left_out_test_imagery"), QStringLiteral("png"), data, QStringLiteral("Bing Road"), QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("left_out_test_terrain"), QStringLiteral("png"), data, QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey),
                               QGCTileCacheDatabase::kInvalidTileSet));
        // An elevation tile set that holds no tiles yet is named, for it adds nothing to the count
        const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
        QVERIFY(other.createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13, terrain, 1).has_value());
    }

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    // A finished import loads the tile sets
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    const QSignalSpy changed(getQGCMapEngine(), &QGCMapEngine::tilesChanged);
    expectAppMessage(QRegularExpression(QStringLiteral("Tiles Not Imported.*Skipped one incompatible tile\\..*Empty Elevation\\.")));
    QVERIFY(manager.importSets(importPath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().first().toString(), QStringLiteral("Bing Road"));
}

void QGCMapEngineManagerTest::_importedMBTilesFileIsATileSetOfItsName()
{
    const QString path = tempFilePath(QStringLiteral("Imported Field.mbtiles"));
    QVERIFY(MBTilesTestFile::create(path, QStringLiteral("('attribution', '<img src=\"logo.png\"><a href=\"https://a.example\">&copy; A &amp; B</a>\n<b>2026</b>')"),
                                    QStringLiteral("(3, 4, 5, x'%1')").arg(MBTilesTestFile::imageHex())));

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    QSignalSpy importedSpy(getQGCMapEngine(), &QGCMapEngine::tilesChanged);
    QVERIFY(manager.importSets(path));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));

    // The text of the credit in the file, which is HTML
    QCOMPARE(manager.importedAttribution(), QStringLiteral("© A & B 2026"));

    const QString importedMap = QGCMapEngineManager::importedMap();
    QCOMPARE(importedSpy.count(), 1);
    QCOMPARE(importedSpy.first().first().toString(), importedMap);
    // Offered to look at, but not to download
    QVERIFY(QGCMapEngineManager::mapProviderList().contains(QStringLiteral("MBTiles")));
    QCOMPARE(QGCMapEngineManager::mapTypeList(QStringLiteral("MBTiles")), QStringList{QStringLiteral("Imported")});
    QVERIFY(!QGCMapEngineManager::mapList().contains(importedMap));

    QTRY_VERIFY_WITH_TIMEOUT(manager.findName(QStringLiteral("Imported Field")), TestTimeout::mediumMs());
    for (int i = 0; i < manager.tileSets()->count(); i++) {
        QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager.tileSets()->get(i));
        if (tileSet && (tileSet->name() == QStringLiteral("Imported Field"))) {
            QCOMPARE(tileSet->mapTypeStr(), importedMap);
            QCOMPARE(tileSet->savedTileCount(), 1U);
            QVERIFY(tileSet->complete());
            manager.deleteTileSet(tileSet);
        }
    }
    QTRY_COMPARE_WITH_TIMEOUT(importedSpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(importedSpy.last().first().toString(), importedMap);
    QTRY_VERIFY_WITH_TIMEOUT(manager.importedAttribution().isEmpty(), TestTimeout::mediumMs());
}

void QGCMapEngineManagerTest::_newSetTileCountIncludesEveryZoomOfItsTerrain()
{
    QGCMapEngineManager manager;
    // The middle of one zoom 13 tile, so the area is a single tile at every zoom
    const auto updateForArea = [&manager]() { manager.updateForCurrentView(8.547, 47.385, 8.548, 47.3845, 5, 5, QStringLiteral("Bing Road")); };

    QVERIFY(manager.setProperty("fetchElevation", false));
    updateForArea();
    QCOMPARE(manager.tileCount(), static_cast<quint64>(1));

    // GeoMap renders from the lower zooms around the area, and planning reads the highest
    QVERIFY(manager.setProperty("fetchElevation", true));
    updateForArea();
    QCOMPARE(manager.tileCount(), static_cast<quint64>(1 + QGCTerrainElevationProvider::kMaxZoom + 1));
}

void QGCMapEngineManagerTest::_listedTileSetsKeepTheirObjects()
{
    getQGCMapEngine()->ensureInitialized();
    const QList<QGCCachedTileSet*> tileSets{createTerrainTileSet(32.02), createTerrainTileSet(33.02)};
    const auto cleanup = qScopeGuard([&tileSets]() { deleteTerrainTileSets(tileSets); });
    QVERIFY(tileSets.at(0) && tileSets.at(1));
    const quint64 idleID = tileSets.at(0)->id();
    const quint64 downloadingID = tileSets.at(1)->id();

    QGCMapEngineManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    // The offline maps page shows both sets. One is downloading.
    manager.loadTileSets();
    waitForTileCache();
    QGCCachedTileSet* const idle = listedTileSet(manager, idleID);
    QGCCachedTileSet* const downloading = listedTileSet(manager, downloadingID);
    QVERIFY(idle);
    QVERIFY(downloading);
    idle->setSavedTileCount(7);
    downloading->setDownloading(true);
    downloading->setSavedTileCount(5);
    const int listedCount = manager.tileSets()->count();

    // The page is opened again
    manager.loadTileSets();
    waitForTileCache();

    // The page, and an editor that is open on a set, are bound to these objects: a replacement
    // would leave them showing a set that nothing updates any more
    QCOMPARE(listedTileSet(manager, idleID), idle);
    QCOMPARE(listedTileSet(manager, downloadingID), downloading);
    QCOMPARE(manager.tileSets()->count(), listedCount);
    // An idle set is brought up to date with the cache. One that is downloading counts for itself.
    QCOMPARE(idle->savedTileCount(), static_cast<quint32>(0));
    QCOMPARE(downloading->savedTileCount(), static_cast<quint32>(5));
}

void QGCMapEngineManagerTest::_tileSetsDeletedForTheirDataVersionLeaveTheList()
{
    getQGCMapEngine()->ensureInitialized();
    const QList<QGCCachedTileSet*> tileSets{createTerrainTileSet(34.02), createTerrainTileSet(35.02)};
    const auto cleanup = qScopeGuard([&tileSets]() { deleteTerrainTileSets(tileSets); });
    QVERIFY(tileSets.at(0) && tileSets.at(1));
    const quint64 deletedID = tileSets.at(0)->id();
    const quint64 keptID = tileSets.at(1)->id();

    QGCMapEngineManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    manager.loadTileSets();
    waitForTileCache();
    QVERIFY(listedTileSet(manager, deletedID));
    QGCCachedTileSet* const kept = listedTileSet(manager, keptID);
    QVERIFY(kept);

    // The page would go on showing a set that is no longer in the cache
    QSignalSpy changedSpy(&manager, &QGCMapEngineManager::tileSetsChanged);
    manager.removeDeletedTileSets({deletedID});
    QVERIFY(!listedTileSet(manager, deletedID));
    QCOMPARE(listedTileSet(manager, keptID), kept);
    QCOMPARE(changedSpy.count(), 1);
}

void QGCMapEngineManagerTest::_deletingATileSetStopsItsDownload()
{
    getQGCMapEngine()->ensureInitialized();
    QGCCachedTileSet* created = createTerrainTileSet(36.02);
    QVERIFY(created);
    const quint64 setID = created->id();
    // If the manager does not come to delete it
    bool deletedByManager = false;
    const auto cleanup = qScopeGuard([&created, &deletedByManager]() {
        if (deletedByManager) {
            delete created;
        } else {
            deleteTerrainTileSets({created});
        }
    });

    QGCMapEngineManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    manager.loadTileSets();
    waitForTileCache();
    QGCCachedTileSet* const listed = listedTileSet(manager, setID);
    QVERIFY(listed);

    ScriptedTerrainDataMonitor monitor;
    monitor.succeedCheck();
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = UnitTestTileGenerator::syntheticTerrariumTileData(1, 1, QGCTerrainElevationProvider::kMaxZoom);
    listed->setDataMonitor(&monitor);
    listed->setNetworkManager(&server);
    listed->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!server.replies.isEmpty(), TestTimeout::mediumMs());

    manager.deleteTileSet(listed);

    // A tile that arrives now would be saved into the set's row after the cache has deleted it,
    // which the cache warns of (a failed foreign key), and a warning fails this test
    for (CannedNetworkReply* const reply : std::as_const(server.replies)) {
        reply->finishNormally();
    }
    QTRY_VERIFY_WITH_TIMEOUT(!listedTileSet(manager, setID), TestTimeout::mediumMs());
    deletedByManager = true;
    waitForTileCache();
}

void QGCMapEngineManagerTest::_importDuringADownload_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<bool>("usable");

    QTest::newRow("sets added: the download goes on") << false << true;
    QTest::newRow("sets replaced: the download ends") << true << true;
    QTest::newRow("replacement refused: the download is resumed") << true << false;
}

void QGCMapEngineManagerTest::_importDuringADownload()
{
    QFETCH(bool, replace);
    QFETCH(bool, usable);
    const bool replaced = replace && usable;

    const QString path = tempFilePath(QStringLiteral("During Download.mbtiles"));
    QVERIFY(MBTilesTestFile::create(path, QString(), QStringLiteral("(3, 4, 5, x'%1')").arg(usable ? MBTilesTestFile::imageHex() : QStringLiteral("00"))));
    getQGCMapEngine()->ensureInitialized();
    const std::unique_ptr<QGCCachedTileSet> created(createTerrainTileSet(36.04));
    QVERIFY(created);
    const quint64 setID = created->id();

    QGCMapEngineManager manager;
    const auto cleanup = qScopeGuard([&manager]() {
        waitForTileCache();
        for (int i = 0; i < manager.tileSets()->count(); i++) {
            const QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager.tileSets()->get(i));
            if (tileSet && !tileSet->defaultSet()) {
                (void) getQGCMapEngine()->addTask(new QGCDeleteTileSetTask(tileSet->id()));
            }
        }
        deleteLoadedTileSets(manager);
    });
    manager.loadTileSets();
    waitForTileCache();
    const QPointer<QGCCachedTileSet> listed(listedTileSet(manager, setID));
    QVERIFY(listed);

    ScriptedTerrainDataMonitor monitor;
    monitor.succeedCheck();
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = UnitTestTileGenerator::syntheticTerrariumTileData(1, 1, QGCTerrainElevationProvider::kMaxZoom);
    listed->setDataMonitor(&monitor);
    listed->setNetworkManager(&server);
    listed->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!server.replies.isEmpty(), TestTimeout::mediumMs());

    const QSignalSpy changed(getQGCMapEngine(), &QGCMapEngine::tilesChanged);
    // The import aborts the replies so far, unless it only adds sets
    const qsizetype abortedReplies = replace ? server.replies.size() : 0;
    if (!usable) {
        expectLogMessage("MapTiles.QGCMapEngineManager", QtWarningMsg, QRegularExpression(QStringLiteral("error:")));
    }
    QVERIFY(manager.setProperty("importReplace", replace));
    QVERIFY(manager.importSets(path));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::mediumMs());
    if (usable) {
        QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(manager.findName(QStringLiteral("During Download")), TestTimeout::mediumMs());
    } else {
        verifyExpectedLogMessage();
    }

    // A replacement removes the previous maps, even those absent from this MBTiles file.
    QCOMPARE(changed.contains({QStringLiteral("Mapbox Streets")}), replaced);
    QCOMPARE(listed->downloading(), !replaced);
    QCOMPARE(listedTileSet(manager, setID) == listed.data(), !replaced);
    if (replaced) {
        delete listed.data();  // no longer listed, so nothing else does
        return;
    }
    QTRY_VERIFY_WITH_TIMEOUT(server.replies.size() > abortedReplies, TestTimeout::mediumMs());
    const QList<CannedNetworkReply*> replies = server.replies.sliced(abortedReplies);
    for (CannedNetworkReply* const reply : replies) {
        reply->finishNormally();
    }
    QTRY_VERIFY_WITH_TIMEOUT(listed->complete(), TestTimeout::mediumMs());
}

void QGCMapEngineManagerTest::_clearingTheCacheLeavesTileSetsAndTheirDownloads()
{
    getQGCMapEngine()->ensureInitialized();
    QGCCachedTileSet* const created = createTerrainTileSet(36.03);
    QVERIFY(created);
    const quint64 setID = created->id();
    const auto cleanup = qScopeGuard([created]() { deleteTerrainTileSets({created}); });

    QGCMapEngineManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    manager.loadTileSets();
    waitForTileCache();
    QGCCachedTileSet* const listed = listedTileSet(manager, setID);
    QVERIFY(listed);
    QGCCachedTileSet* defaultSet = nullptr;
    for (int i = 0; i < manager.tileSets()->count(); i++) {
        QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager.tileSets()->get(i));
        if (tileSet && tileSet->defaultSet()) {
            defaultSet = tileSet;
        }
    }
    QVERIFY(defaultSet);

    ScriptedTerrainDataMonitor monitor;
    monitor.succeedCheck();
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = UnitTestTileGenerator::syntheticTerrariumTileData(1, 1, QGCTerrainElevationProvider::kMaxZoom);
    listed->setDataMonitor(&monitor);
    listed->setNetworkManager(&server);
    listed->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!server.replies.isEmpty(), TestTimeout::mediumMs());

    manager.deleteTileSet(defaultSet);
    QVERIFY(defaultSet->deleting());
    QTRY_VERIFY_WITH_TIMEOUT(!defaultSet->deleting(), TestTimeout::mediumMs());
    waitForTileCache();

    // The page goes on showing the download, which completes
    QCOMPARE(listedTileSet(manager, setID), listed);
    QVERIFY(listed->downloading());
    for (CannedNetworkReply* const reply : std::as_const(server.replies)) {
        reply->finishNormally();
    }
    QTRY_VERIFY_WITH_TIMEOUT(listed->complete(), TestTimeout::mediumMs());
    waitForTileCache();
}

void QGCMapEngineManagerTest::_providerAndTypeSelectEveryMap()
{
    // A word in the names of maps, but no provider
    QCOMPARE(QGCMapEngineManager::mapTypeList(QStringLiteral("Street")), QStringList());

    QStringList selectable;
    for (const QString& provider : QGCMapEngineManager::mapProviderList()) {
        const QStringList types = QGCMapEngineManager::mapTypeList(provider);
        if (types.isEmpty()) {
            selectable.append(provider);
        }
        for (const QString& type : types) {
            selectable.append(provider + u' ' + type);
        }
    }
    QStringList maps = UrlFactory::getProviderTypes();
    for (const QString& elevation : UrlFactory::getElevationProviderTypes()) {
        (void) maps.removeAll(elevation);
    }
    selectable.sort();
    maps.sort();
    QCOMPARE(selectable, maps);
}

void QGCMapEngineManagerTest::_chosenMapFollowsSettingsThatNameAMap()
{
    FlightMapSettings* const settings = SettingsManager::instance()->flightMapSettings();
    settings->mapProvider()->setRawValue(QStringLiteral("Bing"));
    settings->mapType()->setRawValue(QStringLiteral("Hybrid"));
    const QGCMapEngineManager manager;
    QSignalSpy chosenMapSpy(&manager, &QGCMapEngineManager::chosenMapChanged);

    // The settings page sets the provider, then the type. There is no map "CustomURL Hybrid"
    settings->mapProvider()->setRawValue(QStringLiteral("CustomURL"));
    QCOMPARE(manager.chosenMap(), QStringLiteral("Bing Hybrid"));
    settings->mapType()->setRawValue(QStringLiteral("Custom"));
    QCOMPARE(manager.chosenMap(), QStringLiteral("CustomURL Custom"));
    QCOMPARE(chosenMapSpy.count(), 1);

    // Has no types: the one of the provider before stays set
    settings->mapProvider()->setRawValue(QStringLiteral("OpenAIP"));
    QCOMPARE(manager.chosenMap(), QStringLiteral("OpenAIP"));
    QCOMPARE(chosenMapSpy.count(), 2);

    // Terrain is no map to look at
    settings->mapProvider()->setRawValue(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey));
    QCOMPARE(manager.chosenMap(), QStringLiteral("OpenAIP"));
    QCOMPARE(chosenMapSpy.count(), 2);
}

void QGCMapEngineManagerTest::_savedSettingsThatNameNoMapAreRepaired_data()
{
    QTest::addColumn<QString>("provider");
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("repairedProvider");
    QTest::addColumn<QString>("repairedType");  // empty if the provider has no types

    QTest::newRow("OpenStreetMap, as earlier versions saved it") << QStringLiteral("Street") << QStringLiteral("Street Map") << QStringLiteral("OpenStreetMap") << QString();
    QTest::newRow("a provider that is gone") << QStringLiteral("No Such Provider") << QStringLiteral("Map") << QStringLiteral("Bing") << QStringLiteral("Hybrid");
    QTest::newRow("they name a map") << QStringLiteral("Esri") << QStringLiteral("Terrain") << QStringLiteral("Esri") << QStringLiteral("Terrain");
}

void QGCMapEngineManagerTest::_savedSettingsThatNameNoMapAreRepaired()
{
    QFETCH(QString, provider);
    QFETCH(QString, type);
    QFETCH(QString, repairedProvider);
    QFETCH(QString, repairedType);

    FlightMapSettings* const settings = SettingsManager::instance()->flightMapSettings();
    settings->mapProvider()->setRawValue(provider);
    settings->mapType()->setRawValue(type);

    const QGCMapEngineManager manager;
    QCOMPARE(settings->mapProvider()->rawValue().toString(), repairedProvider);
    if (repairedType.isEmpty()) {
        QCOMPARE(manager.chosenMap(), repairedProvider);
    } else {
        QCOMPARE(settings->mapType()->rawValue().toString(), repairedType);
        QCOMPARE(manager.chosenMap(), repairedProvider + u' ' + repairedType);
    }
}

UT_REGISTER_TEST(QGCMapEngineManagerTest)
