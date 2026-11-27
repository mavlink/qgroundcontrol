#include "QGCMapEngineManagerTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "ArchiveFixtures.h"
#include "ElevationMapProvider.h"
#include "FileFixtures.h"
#include "Fixtures/CannedNetwork.h"
#include "QGCCachedTileSet.h"
#include "QGCFormat.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCTileCacheDatabase.h"
#include "QGCWorkDirectory.h"
#include "QGeoFileTileCacheQGC.h"
#include "QmlObjectListModel.h"
#include "ScriptedTerrainDataMonitor.h"
#include "UnitTest.h"
#include "UnitTestTileGenerator.h"

namespace {

/// The directory of the tile database, which an archive is unpacked into
QDir tileDatabaseDirectory()
{
    QGeoFileTileCacheQGC::ensureInitialized();
    return QFileInfo(QGeoFileTileCacheQGC::getDatabaseFilePath()).absoluteDir();
}

/// The directories archives are being unpacked into
QStringList unpackDirectories()
{
    return tileDatabaseDirectory().entryList({QStringLiteral("qgc_tiles_*")}, QDir::Dirs);
}

/// Returns once the tile cache has run every task queued so far and its answers were delivered
void waitForTileCache()
{
    // The cache runs its tasks in order: when it answers this one, it has answered the others
    bool answered = false;
    QObject receiver;
    QGCGetTileDownloadListTask* const task = new QGCGetTileDownloadListTask(UINT64_MAX, 1);
    (void) QObject::connect(task, &QGCGetTileDownloadListTask::tileListFetched, &receiver,
                            [&answered](const QQueue<QGCTile*>& tiles) {
                                qDeleteAll(tiles);
                                answered = true;
                            });
    if (getQGCMapEngine()->addTask(task)) {
        (void) UnitTest::waitForCondition([&answered]() { return answered; }, TestTimeout::mediumMs(),
                                          QStringLiteral("tile cache answered"));
    }
}

/// An offline terrain tile set of a small area in the tile cache, with its tiles left to download.
/// Null if the cache did not create it.
QGCCachedTileSet* createTerrainTileSet(double longitude)
{
    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    QGCCachedTileSet* const tileSet =
        new QGCCachedTileSet(QStringLiteral("Manager Test ") + QString::number(longitude));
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
    return UnitTest::waitForCondition([&saved]() { return saved; }, TestTimeout::mediumMs(),
                                      QStringLiteral("tile set saved"))
               ? tileSet
               : nullptr;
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

void QGCMapEngineManagerTest::_importArchiveRejectsInvalidInput()
{
    QTemporaryDir tempDir;
    QGCMapEngineManager manager;

    QVERIFY(!manager.importArchive(QString()));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("No archive path specified")));

    QVERIFY(!manager.importArchive(QStringLiteral("/nonexistent/archive.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Archive file not found")));

    const QString plainFile = tempDir.filePath(QStringLiteral("qgc_map_manager_plain.txt"));
    QFile file(plainFile);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("not an archive");
    file.close();

    QVERIFY(!manager.importArchive(plainFile));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Not a supported archive format")));

    QFile::remove(plainFile);
}

void QGCMapEngineManagerTest::_importArchiveNoTileDatabase()
{
    QGCMapEngineManager manager;

    QSignalSpy actionSpy(&manager, &QGCMapEngineManager::importActionChanged);
    QVERIFY(actionSpy.isValid());

    QVERIFY(manager.importArchive(QStringLiteral(":/unittest/manifest.json.zip")));

    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    QVERIFY(manager.errorMessage().contains(QStringLiteral("No tile database found in archive")));
}

void QGCMapEngineManagerTest::_importArchiveTellsSkippedTileSet()
{
    // The tile set file has a device name of Windows, which an extraction skips on every system
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("device.zip"));
    QVERIFY(TestFixtures::writeFile(archivePath,
                                    ArchiveFixtures::makeZip({{.name = "Tiles/COM1.qgctiledb", .data = "tiles"}})));

    QGCMapEngineManager manager;
    expectLogMessage("Utilities.LibArchive", QtWarningMsg, QRegularExpression("device name of Windows"));
    QVERIFY(manager.importArchive(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(manager.errorMessage(),
             QStringLiteral("No tile database found in archive (entries skipped for their names or types: 1)"));
}

void QGCMapEngineManagerTest::_importSetsUnpacksArchive()
{
    // The import of the Offline Maps page takes an archive as it takes a tile set file
    QGCMapEngineManager manager;
    QVERIFY(manager.importSets(QStringLiteral(":/unittest/manifest.json.zip")));

    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().contains(QStringLiteral("No tile database found in archive")),
             qPrintable(manager.errorMessage()));
}

void QGCMapEngineManagerTest::_importArchiveUnpacksOnlyTileSetFiles()
{
    // Beside its notes the archive holds a file no disk has room for, which declares 2^50 bytes. Neither has the
    // name of a tile set file, so neither is unpacked: the archive is read to its end, and has no tile set
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("no-tiles.zip"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeZip(
                         {{.name = "notes.txt", .data = "notes"},
                          {.name = "vast.bin", .data = QByteArray(512, 'x'), .declaredSize = Q_INT64_C(1) << 50}})));

    QGCMapEngineManager manager;
    QVERIFY(manager.importArchive(archivePath));

    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().contains(QStringLiteral("No tile database found in archive")),
             qPrintable(manager.errorMessage()));
}

void QGCMapEngineManagerTest::_importArchiveFindsExportedFile()
{
    // A file with the extension exportSets() gives its files, in a directory of the archive. It is no tile set, so
    // the import that is handed it fails
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("tiles.zip"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeZip({{.name = "sets/export.qgctiledb", .data = "not a database"}})));

    const QStringList unpackedBefore = unpackDirectories();

    QGCMapEngineManager manager;
    expectLogMessage("QtLocationPlugin.QGCMapEngineManager", QtWarningMsg,
                     QRegularExpression("is not a tile set file"));
    QVERIFY(manager.importArchive(archivePath));
    QTRY_VERIFY_WITH_TIMEOUT(!manager.errorMessage().isEmpty(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    // The import task's own sentence, not framed as an error of the database
    QCOMPARE(manager.errorMessage(), QStringLiteral("export.qgctiledb is not a tile set file of QGroundControl"));

    // What was unpacked for the import is removed again, and the import has ended: the page lets the user go on
    QTRY_COMPARE_WITH_TIMEOUT(unpackDirectories(), unpackedBefore, TestTimeout::mediumMs());
    QCOMPARE(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone);
}

void QGCMapEngineManagerTest::_importFailureShownEachTime_data()
{
    QTest::addColumn<QByteArray>("entryName");
    QTest::addColumn<QString>("message");

    QTest::newRow("refused before the import task")
        << QByteArray("notes.txt") << QStringLiteral("No tile database found in archive");
    QTest::newRow("refused by the import task")
        << QByteArray("export.qgctiledb")
        << QStringLiteral("export.qgctiledb is not a tile set file of QGroundControl");
}

void QGCMapEngineManagerTest::_importFailureShownEachTime()
{
    // The pages open their error dialog when the message changes: a user who imports the same file again must be
    // told again
    QFETCH(QByteArray, entryName);
    QFETCH(QString, message);
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("again.zip"));
    QVERIFY(TestFixtures::writeFile(archivePath,
                                    ArchiveFixtures::makeZip({{.name = entryName, .data = "not a database"}})));

    QGCMapEngineManager manager;
    QStringList shown;
    (void) connect(&manager, &QGCMapEngineManager::errorMessageChanged, &manager, [&manager, &shown]() {
        if (!manager.errorMessage().isEmpty()) {
            shown.append(manager.errorMessage());
        }
    });
    ignoreLogMessage("QtLocationPlugin.QGCMapEngineManager", QtWarningMsg,
                     QRegularExpression("is not a tile set file"));
    for (int attempt = 1; attempt <= 2; ++attempt) {
        QVERIFY(manager.importSets(archivePath));
        QTRY_COMPARE_WITH_TIMEOUT(shown.count(), attempt, TestTimeout::mediumMs());
        QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                                  TestTimeout::mediumMs());
    }
    QCOMPARE(shown, QStringList({message, message}));
}

void QGCMapEngineManagerTest::_importArchiveRejectsSeveralTileSets()
{
    // Which of the two files is meant cannot be told, so neither is imported. The second is not unpacked: it
    // declares more than any disk holds
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("two.zip"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeZip(
                         {{.name = "export.qgctiledb", .data = "not a database"},
                          {.name = "other.db", .data = QByteArray(512, 'x'), .declaredSize = Q_INT64_C(1) << 50}})));

    const QStringList unpackedBefore = unpackDirectories();

    QGCMapEngineManager manager;
    QVERIFY(manager.importArchive(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().contains(QStringLiteral("more than one tile set file")),
             qPrintable(manager.errorMessage()));
    QCOMPARE(unpackDirectories(), unpackedBefore);
}

void QGCMapEngineManagerTest::_importArchiveIgnoresAppleDouble_data()
{
    QTest::addColumn<QList<QByteArray>>("entryNames");
    QTest::addColumn<QString>("message");

    // An import that gets to the task, which refuses the file of the test: the companion was not counted
    const QString taskMessage = QStringLiteral("offline.qgctiledb is not a tile set file of QGroundControl");
    QTest::newRow("Finder, under __MACOSX")
        << QList<QByteArray>{"offline.qgctiledb", "__MACOSX/._offline.qgctiledb"} << taskMessage;
    QTest::newRow("beside the file, first")
        << QList<QByteArray>{"._offline.qgctiledb", "offline.qgctiledb"} << taskMessage;
    QTest::newRow("a companion only") << QList<QByteArray>{"__MACOSX/._offline.qgctiledb"}
                                      << QStringLiteral("No tile database found in archive");
}

void QGCMapEngineManagerTest::_importArchiveIgnoresAppleDouble()
{
    // macOS packs the extended attributes of a file into "._<name>" beside it, or under __MACOSX/ in an archive that
    // Finder makes: it has the name of the tile set file, and is no tile set
    QFETCH(QList<QByteArray>, entryNames);
    QFETCH(QString, message);
    QList<ArchiveFixtures::ZipEntry> entries;
    for (const QByteArray& name : std::as_const(entryNames)) {
        entries.append({.name = name, .data = "not a database"});
    }
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("finder.zip"));
    QVERIFY(TestFixtures::writeFile(archivePath, ArchiveFixtures::makeZip(entries)));

    QGCMapEngineManager manager;
    ignoreLogMessage("QtLocationPlugin.QGCMapEngineManager", QtWarningMsg,
                     QRegularExpression("is not a tile set file"));
    QVERIFY(manager.importArchive(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.errorMessage(), message, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
}

void QGCMapEngineManagerTest::_importArchiveStopsAtSizeLimit()
{
    // A tile set of zeros, 128 MiB in an archive of a few hundred KiB: far more than a tile set grows by. The name,
    // as a URL-encoded download may have it, holds the markers that a message substitutes
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("zeros%2C%1.zip"));
    QVERIFY(ArchiveFixtures::writeZipOfZeros(archivePath, "zeros.qgctiledb", Q_INT64_C(128) * 1024 * 1024));

    const QStringList unpackedBefore = unpackDirectories();

    QGCMapEngineManager manager;
    QVERIFY(manager.importArchive(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::longMs());
    // The archive is small, so its limit is the least one: the message names the archive, the limit and the rule
    const QString limit = QGC::bigSizeToString(Q_UINT64_C(64) * 1024 * 1024);
    QCOMPARE(manager.errorMessage(), QStringLiteral("The tile set in zeros%2C%1.zip is larger than ") + limit +
                                         QStringLiteral(": a tile set archive may unpack to 20 times its size, ") +
                                         limit + QStringLiteral(" at least"));
    QCOMPARE(unpackDirectories(), unpackedBefore);
}

void QGCMapEngineManagerTest::_importArchiveRemovedWithManager()
{
    QTemporaryDir tempDir;
    const QString archivePath = tempDir.filePath(QStringLiteral("tiles.zip"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeZip({{.name = "export.qgctiledb", .data = QByteArray(200000, 't')}})));

    const QStringList unpackedBefore = unpackDirectories();

    // A manager that is destroyed while it unpacks an archive stops, and leaves nothing beside the tile database
    {
        QGCMapEngineManager manager;
        QVERIFY(manager.importArchive(archivePath));
    }
    QCOMPARE(unpackDirectories(), unpackedBefore);
}

void QGCMapEngineManagerTest::_importArchiveRejectsWhenAlreadyImporting()
{
    QGCMapEngineManager manager;
    manager.setImportAction(QGCMapEngineManager::ImportAction::ActionImporting);

    QVERIFY(!manager.importArchive(QStringLiteral(":/unittest/manifest.json.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Import already in progress")));

    // Neither does the import of the Offline Maps page start a second one, or forget the one that runs
    manager.setErrorMessage(QString());
    QVERIFY(!manager.importSets(QStringLiteral(":/unittest/manifest.json.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Import already in progress")));
    QCOMPARE(manager.importAction(), QGCMapEngineManager::ImportAction::ActionImporting);
}

void QGCMapEngineManagerTest::_importArchiveOfFormatNotInThisBuild()
{
#if defined(QGC_ENABLE_7ZIP) && defined(QGC_ENABLE_TAR)
    QSKIP("This build extracts every archive format");
#else
    // An archive that the file dialog does not list can still be picked or dropped: its name shows what it is
    QTemporaryDir tempDir;
#ifndef QGC_ENABLE_TAR
    const QString archivePath = tempDir.filePath(QStringLiteral("tiles.tar"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeTar({{.name = "export.qgctiledb", .data = "not a database"}})));
#else
    const QString archivePath = tempDir.filePath(QStringLiteral("tiles.7z"));
    QVERIFY(TestFixtures::writeFile(archivePath, QByteArray::fromHex("377abcaf271c0004") + QByteArray(56, '\x01')));
#endif

    const QStringList unpackedBefore = unpackDirectories();

    QGCMapEngineManager manager;
    QVERIFY(manager.importSets(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());

    // The import ends as a failed one does: the page shows why and lets the user go on, and nothing is left
    QVERIFY2(manager.errorMessage().contains(QStringLiteral("the archive format is not supported by this build")),
             qPrintable(manager.errorMessage()));
    QVERIFY2(manager.errorMessage().contains(QStringLiteral("Unrecognized archive format")),
             qPrintable(manager.errorMessage()));
    QCOMPARE(unpackDirectories(), unpackedBefore);
#endif
}

void QGCMapEngineManagerTest::_importArchivePatterns()
{
    // The file dialog of the import lists the archives this build extracts, and no other
    QStringList expected{QStringLiteral("*.zip")};
#ifdef QGC_ENABLE_7ZIP
    expected.append(QStringLiteral("*.7z"));
#endif
#ifdef QGC_ENABLE_TAR
    expected.append({QStringLiteral("*.tar"), QStringLiteral("*.tar.gz"), QStringLiteral("*.tgz"),
                     QStringLiteral("*.tar.xz"), QStringLiteral("*.txz")});
#ifdef QGC_ENABLE_ZSTD
    expected.append({QStringLiteral("*.tar.zst"), QStringLiteral("*.tar.zstd")});
#endif
#ifdef QGC_ENABLE_BZIP2
    expected.append({QStringLiteral("*.tar.bz2"), QStringLiteral("*.tbz2"), QStringLiteral("*.tbz")});
#endif
#ifdef QGC_ENABLE_LZ4
    expected.append(QStringLiteral("*.tar.lz4"));
#endif
#endif
    expected.sort();

    const QGCMapEngineManager manager;
    QStringList patterns = manager.property("importArchivePatterns").toStringList();
    patterns.sort();
    QCOMPARE(patterns, expected);
}

void QGCMapEngineManagerTest::_importArchiveRemovesStaleDirectories()
{
    // Left behind by an import that crashed: a directory without a lock, with a tile set file in it
    const QDir databaseDirectory = tileDatabaseDirectory();
    const QString stale = QStringLiteral("qgc_tiles_stale");
    QVERIFY(databaseDirectory.mkdir(stale));
    QVERIFY(TestFixtures::writeFile(databaseDirectory.filePath(stale + QStringLiteral("/left.qgctiledb")), "left"));
    // The directory of an import that another QGC runs
    const QGCWorkDirectory running(databaseDirectory.path(), QStringLiteral("qgc_tiles_"));
    QVERIFY(running.isValid());

    QGCMapEngineManager manager;
    QVERIFY(manager.importArchive(QStringLiteral(":/unittest/manifest.json.zip")));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());

    QCOMPARE(unpackDirectories(), QStringList{QFileInfo(running.path()).fileName()});
}

void QGCMapEngineManagerTest::_importArchiveRoomToUnpack_data()
{
    QTest::addColumn<qint64>("bytesAvailable");
    QTest::addColumn<bool>("refused");

    // The archive has 1000 bytes. Free space that is not known, as QStorageInfo reports it, never refuses
    QTest::newRow("not known") << qint64{-1} << false;
    QTest::newRow("less") << qint64{999} << true;
    QTest::newRow("as much") << qint64{1000} << false;
}

void QGCMapEngineManagerTest::_importArchiveRoomToUnpack()
{
    QFETCH(qint64, bytesAvailable);
    QFETCH(bool, refused);

    QCOMPARE(QGCMapEngineManager::lacksRoomToUnpack(bytesAvailable, 1000), refused);
}

void QGCMapEngineManagerTest::_importArchiveReplacesFromBesideDatabase()
{
    // A tile set with one tile, exported as the Offline Maps page exports it
    QTemporaryDir tempDir;
    const QString exportPath = tempDir.filePath(QStringLiteral("export.qgctiledb"));
    {
        QGCTileCacheDatabase source(tempDir.filePath(QStringLiteral("source.db")));
        QVERIFY(source.init());
        QVERIFY(source.connectDB());
        QVERIFY(source.saveTile(QStringLiteral("archived_tile"), QStringLiteral("png"), QByteArray(50, 'T'),
                                QStringLiteral("Bing Road"), QGCTileCacheDatabase::kInvalidTileSet));
        QList<TileSetRecord> sets = source.getTileSets();
        QCOMPARE(sets.size(), 1);
        sets[0].numTiles = 1;
        QVERIFY(source.exportSets(sets, exportPath, nullptr).success);
    }
    QFile exported(exportPath);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    const QString archivePath = tempDir.filePath(QStringLiteral("tiles.zip"));
    QVERIFY(TestFixtures::writeFile(
        archivePath, ArchiveFixtures::makeZip({{.name = "sets/export.qgctiledb", .data = exported.readAll()}})));

    const QStringList unpackedBefore = unpackDirectories();

    QGCMapEngineManager manager;
    manager.setProperty("importReplace", true);
    // The tile set is unpacked beside the tile database, where it is while the extraction reports its progress
    bool unpackedBesideDatabase = false;
    (void) connect(&manager, &QGCMapEngineManager::actionProgressChanged, &manager, [&]() {
        unpackedBesideDatabase = unpackedBesideDatabase || (unpackDirectories() != unpackedBefore);
    });
    QVERIFY(manager.importArchive(archivePath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));
    QVERIFY(unpackedBesideDatabase);
    QCOMPARE(unpackDirectories(), unpackedBefore);
}

void QGCMapEngineManagerTest::_importTellsTheUserOfTerrainItLeftOut()
{
    QTemporaryDir tempDir;
    const QString importPath = tempDir.filePath(QStringLiteral("other.db"));
    {
        // Another cache's terrain, of a data version its file does not record
        QGCTileCacheDatabase other(importPath);
        QVERIFY(other.init());
        QVERIFY(other.connectDB());
        const QByteArray data(40, 'M');
        QVERIFY(other.saveTile(QStringLiteral("left_out_test_imagery"), QStringLiteral("png"), data,
                               QStringLiteral("Bing Road"), QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(other.saveTile(QStringLiteral("left_out_test_terrain"), QStringLiteral("png"), data,
                               QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey),
                               QGCTileCacheDatabase::kInvalidTileSet));
        // An elevation tile set that holds no tiles yet is named, for it adds nothing to the count
        const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
        QVERIFY(other
                    .createTileSet(QStringLiteral("Empty Elevation"), terrain, 10.021, 10.02, 10.02, 10.021, 13, 13,
                                   terrain, 1)
                    .has_value());
    }

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    // A finished import loads the tile sets
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    expectAppMessage(QRegularExpression(QStringLiteral(
        "Terrain Not Imported.*left out of the import: 1\\. Elevation tile sets left out: Empty Elevation\\.")));
    QVERIFY(manager.importSets(importPath));
    QTRY_COMPARE_WITH_TIMEOUT(manager.importAction(), QGCMapEngineManager::ImportAction::ActionDone,
                              TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY2(manager.errorMessage().isEmpty(), qPrintable(manager.errorMessage()));
}

void QGCMapEngineManagerTest::_newSetTileCountIncludesEveryZoomOfItsTerrain()
{
    QGCMapEngineManager manager;
    // The middle of one zoom 13 tile, so the area is a single tile at every zoom
    const auto updateForArea = [&manager]() {
        manager.updateForCurrentView(8.547, 47.385, 8.548, 47.3845, 5, 5, QStringLiteral("Bing Road"));
    };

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

UT_REGISTER_TEST(QGCMapEngineManagerTest, TestLabel::Unit)
