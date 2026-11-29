#include "QGCMapEngineManagerTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCTileCacheDatabase.h"
#include "QmlObjectListModel.h"
#include "UnitTest.h"

namespace {

/// Records the tile sets whose download would be resumed, in place of downloading them
class ResumeRecordingManager : public QGCMapEngineManager
{
public:
    QList<quint64> resumed;

protected:
    void _resumeDownload(QGCCachedTileSet* tileSet) final { resumed.append(tileSet->id()); }
};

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

void QGCMapEngineManagerTest::_importArchiveRejectsWhenAlreadyImporting()
{
    QGCMapEngineManager manager;
    manager.setImportAction(QGCMapEngineManager::ImportAction::ActionImporting);

    QVERIFY(!manager.importArchive(QStringLiteral(":/unittest/manifest.json.zip")));
    QVERIFY(manager.errorMessage().contains(QStringLiteral("Import already in progress")));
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
    }

    getQGCMapEngine()->ensureInitialized();
    QGCMapEngineManager manager;
    // A finished import loads the tile sets
    const auto cleanup = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    expectAppMessage(QRegularExpression(QStringLiteral("Terrain Not Imported.*left out of the import: 1\\.")));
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

void QGCMapEngineManagerTest::_resumesTheDownloadOfTheNamedTileSetsOnly()
{
    getQGCMapEngine()->ensureInitialized();

    // Two offline terrain sets that both have tiles left to download
    const QList<QGCCachedTileSet*> tileSets{createTerrainTileSet(30.02), createTerrainTileSet(31.02)};
    const auto cleanup = qScopeGuard([&tileSets]() { deleteTerrainTileSets(tileSets); });
    QVERIFY(tileSets.at(0) && tileSets.at(1));
    const quint64 requeuedID = tileSets.at(0)->id();

    ResumeRecordingManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });

    // The one whose tiles a data version change deleted. The other is as its user left it.
    manager.resumeTileSets({requeuedID});
    waitForTileCache();
    QCOMPARE(manager.resumed, QList<quint64>{requeuedID});
}

void QGCMapEngineManagerTest::_listedTileSetsKeepTheirObjects_data()
{
    QTest::addColumn<bool>("byResume");

    QTest::newRow("the offline maps page is opened again") << false;
    QTest::newRow("a data version change resumes a set") << true;
}

void QGCMapEngineManagerTest::_listedTileSetsKeepTheirObjects()
{
    QFETCH(bool, byResume);

    getQGCMapEngine()->ensureInitialized();
    const QList<QGCCachedTileSet*> tileSets{createTerrainTileSet(32.02), createTerrainTileSet(33.02)};
    const auto cleanup = qScopeGuard([&tileSets]() { deleteTerrainTileSets(tileSets); });
    QVERIFY(tileSets.at(0) && tileSets.at(1));
    const quint64 idleID = tileSets.at(0)->id();
    const quint64 downloadingID = tileSets.at(1)->id();

    ResumeRecordingManager manager;
    const auto deleteLoaded = qScopeGuard([&manager]() { deleteLoadedTileSets(manager); });
    const auto listed = [&manager](quint64 setID) -> QGCCachedTileSet* {
        for (int i = 0; i < manager.tileSets()->count(); i++) {
            QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager.tileSets()->get(i));
            if (tileSet && (tileSet->id() == setID)) {
                return tileSet;
            }
        }
        return nullptr;
    };

    // The offline maps page shows both sets. One has lost its tiles to a data version change
    // since, and the other is downloading.
    manager.loadTileSets();
    waitForTileCache();
    QGCCachedTileSet* const idle = listed(idleID);
    QGCCachedTileSet* const downloading = listed(downloadingID);
    QVERIFY(idle);
    QVERIFY(downloading);
    idle->setSavedTileCount(7);
    downloading->setDownloading(true);
    downloading->setSavedTileCount(5);
    const int listedCount = manager.tileSets()->count();

    if (byResume) {
        manager.resumeTileSets({idleID});
    } else {
        manager.loadTileSets();
    }
    waitForTileCache();

    // The page, and an editor that is open on a set, are bound to these objects: a replacement
    // would leave them showing a set that nothing updates any more
    QCOMPARE(listed(idleID), idle);
    QCOMPARE(listed(downloadingID), downloading);
    QCOMPARE(manager.tileSets()->count(), listedCount);
    // An idle set is brought up to date with the cache. One that is downloading counts for itself.
    QCOMPARE(idle->savedTileCount(), static_cast<quint32>(0));
    QCOMPARE(downloading->savedTileCount(), static_cast<quint32>(5));
    QCOMPARE(manager.resumed, byResume ? QList<quint64>{idleID} : QList<quint64>{});
}

UT_REGISTER_TEST(QGCMapEngineManagerTest, TestLabel::Unit)
