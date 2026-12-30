#include "QGCCacheWorkerTest.h"

#include <QtPositioning/QGeoCoordinate>
#include <QtSql/QSqlQuery>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "BaseClasses/TerrainTest.h"
#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileCacheDatabase.h"
#include "QGCTileCacheWorker.h"
#include "TerrainTile.h"

static const QString kTestProviderType = QStringLiteral("Bing Road");

void QGCCacheWorkerTest::initTestCase()
{
    UnitTest::initTestCase();
    QVERIFY2(UrlFactory::getMapIdFromProviderType(kTestProviderType) != -1, ("Provider type '" + kTestProviderType.toLatin1() + "' not available in this build").constData());
}

bool QGCCacheWorkerTest::_startWorker(QGCCacheWorker& worker, int timeoutMs)
{
    bool totalsReceived = false;
    auto conn = connect(&worker, &QGCCacheWorker::updateTotals, this, [&]() { totalsReceived = true; }, Qt::QueuedConnection);

    auto* initTask = new QGCMapTask(QGCMapTask::TaskType::taskInit);
    if (!worker.enqueueTask(initTask)) {
        disconnect(conn);
        return false;
    }

    const bool ok = UnitTest::waitForCondition([&]() { return totalsReceived; }, timeoutMs, QStringLiteral("QGCCacheWorker::updateTotals"));
    disconnect(conn);
    return ok;
}

void QGCCacheWorkerTest::_testStartAndStop()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("start_stop.db"));
    QVERIFY(!worker.isRunning());

    QVERIFY(_startWorker(worker));
    QVERIFY(worker.isRunning());

    worker.stop();
    QVERIFY(worker.wait(TestTimeout::mediumMs()));
    QVERIFY(!worker.isRunning());
}

void QGCCacheWorkerTest::_testEnqueueBeforeInit()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("pre_init.db"));

    auto* task = new QGCFetchTileTask(QStringLiteral("hash"));
    bool errorReceived = false;
    connect(task, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { errorReceived = true; });
    QVERIFY(!worker.enqueueTask(task));
    QVERIFY_TRUE_WAIT(errorReceived, TestTimeout::shortMs());
}

void QGCCacheWorkerTest::_testUpdateTotalsOnInit()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("totals.db"));

    quint32 totalTiles = UINT32_MAX;
    quint64 totalSize = UINT64_MAX;
    auto conn = connect(
        &worker, &QGCCacheWorker::updateTotals, this,
        [&](quint32 tiles, quint64 size, quint32, quint64) {
            totalTiles = tiles;
            totalSize = size;
        },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(new QGCMapTask(QGCMapTask::TaskType::taskInit)));
    QTRY_VERIFY_WITH_TIMEOUT(totalTiles != UINT32_MAX, TestTimeout::mediumMs());
    disconnect(conn);

    QCOMPARE(totalTiles, static_cast<quint32>(0));
    QCOMPARE(totalSize, static_cast<quint64>(0));

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testSaveAndFetchTile()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("save_fetch.db"));
    QVERIFY(_startWorker(worker));

    auto* tile = new QGCCacheTile(QStringLiteral("h1"), QByteArray("tile_data"), QStringLiteral("png"), kTestProviderType);
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));

    // Fetch — FIFO guarantees save completes first
    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("h1"));
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY2(fetched != nullptr, "Expected tile to be fetched");
    QVERIFY(!fetchError);
    QCOMPARE(fetched->hash, QStringLiteral("h1"));
    QCOMPARE(fetched->img, QByteArray("tile_data"));
    QCOMPARE(fetched->format, QStringLiteral("png"));
    delete fetched;

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testFetchTileNotFound()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("not_found.db"));
    QVERIFY(_startWorker(worker));

    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("nonexistent"));
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY(fetched == nullptr);
    QVERIFY(fetchError);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testFetchMapTileMissServesFakeTile()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("map_miss_fake.db"));
    QVERIFY(_startWorker(worker));

    // Cache miss on a valid map provider hash: under unit tests the worker must
    // serve a fake tile instead of erroring, so the map UI never falls back to
    // real network fetches.
    const QString hash = UrlFactory::getTileHash(kTestProviderType, 1, 2, 3);
    auto* fetchTask = new QGCFetchTileTask(hash);
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY2(fetched != nullptr, "Expected fake tile on map tile cache miss under unit tests");
    QVERIFY(!fetchError);
    QCOMPARE(fetched->hash, hash);
    QCOMPARE(fetched->type, kTestProviderType);
    QVERIFY(!fetched->img.isEmpty());
    QCOMPARE(fetched->format, QStringLiteral("png"));
    delete fetched;

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testFetchElevationTileMissServesSyntheticTerrain()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("elev_miss.db"));
    QVERIFY(_startWorker(worker));

    // An elevation tile cache miss serves a synthetic terrain tile built from the
    // unit test terrain regions, with 0 height everywhere else.
    const QString elevationType = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    const QGeoCoordinate flatCenter = UnitTestTerrainData::flat10Region.center();
    const std::optional<TerrainSample> flatSample = TerrainSample::at(flatCenter);
    QVERIFY(flatSample.has_value());
    const QString hash = UrlFactory::getTileHash(elevationType, flatSample->tile().x, flatSample->tile().y, TerrainTile::kZoom);

    auto* fetchTask = new QGCFetchTileTask(hash);
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY2(fetched != nullptr, "Expected synthetic terrain tile on elevation cache miss under unit tests");
    QVERIFY(!fetchError);
    QCOMPARE(fetched->hash, hash);
    QCOMPARE(fetched->type, elevationType);
    QCOMPARE(fetched->format, QStringLiteral("png"));

    const std::optional<TerrainTile> tile = TerrainTile::fromPng(fetched->img);
    QVERIFY(tile.has_value());
    QCOMPARE(flatSample->height([&tile](const TerrainTile::Key&) { return &*tile; }), UnitTestTerrainData::Flat10Region::amslElevation);
    delete fetched;

    // A tile far away from the test regions serves 0 heights
    const std::optional<TerrainSample> farSample = TerrainSample::at(QGeoCoordinate(0.005, 0.005));
    QVERIFY(farSample.has_value());
    auto* farTask = new QGCFetchTileTask(UrlFactory::getTileHash(elevationType, farSample->tile().x, farSample->tile().y, TerrainTile::kZoom));
    QGCCacheTile* farFetched = nullptr;
    bool farError = false;
    connect(farTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { farFetched = t; }, Qt::QueuedConnection);
    connect(farTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { farError = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(farTask));
    QTRY_VERIFY_WITH_TIMEOUT(farFetched || farError, TestTimeout::mediumMs());
    QVERIFY2(farFetched != nullptr, "Expected synthetic terrain tile for coordinate outside test regions");
    QVERIFY(!farError);

    const std::optional<TerrainTile> farTile = TerrainTile::fromPng(farFetched->img);
    QVERIFY(farTile.has_value());
    QCOMPARE(farSample->height([&farTile](const TerrainTile::Key&) { return &*farTile; }), 0.0);
    delete farFetched;

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testFetchTileSets()
{
    const QString databasePath = tempFilePath("tile_sets.db");
    {
        QGCTileCacheDatabase db(databasePath);
        QVERIFY(db.init());
        QVERIFY(db.connectDB());
        // The name that the map had in earlier versions
        QVERIFY(db.createTileSet(QStringLiteral("Older Set"), QStringLiteral("Street Map"), 10.021, 10.02, 10.02, 10.021, 5, 5, QStringLiteral("OpenStreetMap"), 1).has_value());
    }
    QGCCacheWorker worker;
    worker.setDatabaseFile(databasePath);
    QVERIFY(_startWorker(worker));

    // Wait for updateTotals after the fetch task completes to know all sets were emitted
    bool taskDone = false;
    auto totalsConn = connect(&worker, &QGCCacheWorker::updateTotals, this, [&]() { taskDone = true; }, Qt::QueuedConnection);

    QList<QGCCachedTileSet*> sets;
    auto* fetchTask = new QGCFetchTileSetTask();
    connect(fetchTask, &QGCFetchTileSetTask::tileSetFetched, this, [&](QGCCachedTileSet* set) { sets.append(set); }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(taskDone, TestTimeout::mediumMs());
    disconnect(totalsConn);

    QCOMPARE(sets.size(), 2);
    QVERIFY(sets[0]->defaultSet());
    QCOMPARE(sets[0]->name(), QStringLiteral("Default Tile Set"));
    QCOMPARE(sets[1]->name(), QStringLiteral("Older Set"));
    QCOMPARE(sets[1]->mapTypeStr(), QStringLiteral("OpenStreetMap"));
    qDeleteAll(sets);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testCreateAndDeleteTileSet()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("create_delete.db"));
    QVERIFY(_startWorker(worker));

    auto* tileSet = new QGCCachedTileSet(QStringLiteral("Test Set"));
    tileSet->setMapTypeStr(QStringLiteral("TestMap"));
    tileSet->setType(kTestProviderType);
    tileSet->setTopleftLat(37.0);
    tileSet->setTopleftLon(-122.0);
    tileSet->setBottomRightLat(36.0);
    tileSet->setBottomRightLon(-121.0);
    tileSet->setMinZoom(5);
    tileSet->setMaxZoom(5);
    tileSet->setTotalTileCount(1);

    auto* createTask = new QGCCreateTileSetTask(tileSet);
    QGCCachedTileSet* savedSet = nullptr;
    bool createError = false;
    connect(createTask, &QGCCreateTileSetTask::tileSetSaved, this, [&](QGCCachedTileSet* set) { savedSet = set; }, Qt::QueuedConnection);
    connect(createTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { createError = true; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(createTask));
    QTRY_VERIFY_WITH_TIMEOUT(savedSet || createError, TestTimeout::mediumMs());
    QVERIFY2(savedSet != nullptr, "Expected tile set to be created");
    QVERIFY(!createError);
    QVERIFY(savedSet->id() != 0);

    // Delete it
    const quint64 setID = savedSet->id();
    auto* deleteTask = new QGCDeleteTileSetTask(setID);
    quint64 deletedID = 0;
    connect(deleteTask, &QGCDeleteTileSetTask::tileSetDeleted, this, [&](quint64 id) { deletedID = id; }, Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(deleteTask));
    QTRY_VERIFY_WITH_TIMEOUT(deletedID != 0, TestTimeout::mediumMs());
    QCOMPARE(deletedID, setID);

    delete savedSet;

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testPruneCache()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("prune.db"));
    QVERIFY(_startWorker(worker));

    for (int i = 0; i < 10; i++) {
        auto* tile = new QGCCacheTile(QStringLiteral("pr_%1").arg(i), QByteArray(100, 'P'), QStringLiteral("png"), kTestProviderType);
        QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));
    }

    auto* pruneTask = new QGCPruneCacheTask(500);
    bool pruneDone = false;
    connect(pruneTask, &QGCPruneCacheTask::pruned, this, [&]() { pruneDone = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(pruneTask));
    QTRY_VERIFY_WITH_TIMEOUT(pruneDone, TestTimeout::mediumMs());

    // Trigger totals to verify count decreased
    quint32 remaining = UINT32_MAX;
    auto conn = connect(&worker, &QGCCacheWorker::updateTotals, this, [&](quint32 tiles, quint64, quint32, quint64) { remaining = tiles; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(new QGCMapTask(QGCMapTask::TaskType::taskInit)));
    QTRY_VERIFY_WITH_TIMEOUT(remaining != UINT32_MAX, TestTimeout::mediumMs());
    disconnect(conn);

    QVERIFY2(remaining < 10, qPrintable(QStringLiteral("Expected fewer than 10 tiles after prune, got %1").arg(remaining)));

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_failedPruneDoesNotTriggerAnotherPrune()
{
    const QString path = tempFilePath(QStringLiteral("failed-prune.db"));
    {
        QGCTileCacheDatabase db(path);
        QVERIFY(db.init() && db.connectDB());
        QVERIFY(db.saveTile(QStringLiteral("tile"), QStringLiteral("png"), QByteArray(100, 'P'), kTestProviderType, QGCTileCacheDatabase::kInvalidTileSet));
        QVERIFY(QSqlQuery(db.database()).exec(QStringLiteral("CREATE TRIGGER failPrune BEFORE DELETE ON Tiles BEGIN SELECT RAISE(ABORT, 'test failure'); END")));
    }
    QGCCacheWorker worker;
    worker.setDatabaseFile(path);
    QVERIFY(_startWorker(worker));
    QSignalSpy totals(&worker, &QGCCacheWorker::updateTotals);
    auto* const prune = new QGCPruneCacheTask(50);
    QSignalSpy failed(prune, &QGCMapTask::error);
    QVERIFY(worker.enqueueTask(prune));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, TestTimeout::mediumMs());
    worker.stop();
    QVERIFY(worker.wait(TestTimeout::mediumMs()));
    QVERIFY(totals.isEmpty());
}

void QGCCacheWorkerTest::_testUpdateDataVersion()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("data_version.db"));
    QVERIFY(_startWorker(worker));

    const QString terrain = QStringLiteral("QGC Terrain");
    QVERIFY(worker.enqueueTask(new QGCUpdateDataVersionTask(terrain, QStringLiteral("1.0.0"))));
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(new QGCCacheTile(QStringLiteral("terrain"), QByteArray(100, 'T'), QStringLiteral("png"), terrain))));
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(new QGCCacheTile(QStringLiteral("imagery"), QByteArray(100, 'I'), QStringLiteral("png"), kTestProviderType))));

    quint32 remaining = UINT32_MAX;
    auto conn = connect(&worker, &QGCCacheWorker::updateTotals, this, [&](quint32 tiles, quint64, quint32, quint64) { remaining = tiles; }, Qt::QueuedConnection);

    // The cached terrain tile belongs to the version before, so it is discarded
    QList<bool> results;
    for (int update = 0; update < 2; update++) {
        auto* task = new QGCUpdateDataVersionTask(terrain, QStringLiteral("1.0.1"));
        connect(task, &QGCUpdateDataVersionTask::versionUpdated, this, [&](bool tilesDeleted) { results.append(tilesDeleted); }, Qt::QueuedConnection);
        QVERIFY(worker.enqueueTask(task));
    }
    QTRY_COMPARE_WITH_TIMEOUT(results, (QList<bool>{true, false}), TestTimeout::mediumMs());

    // The totals the offline map page shows follow without a restart
    QTRY_COMPARE_WITH_TIMEOUT(remaining, static_cast<quint32>(1), TestTimeout::mediumMs());
    disconnect(conn);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_createCacheWithRetiredTileSet(const QString& path, const QString& setName)
{
    QGCTileCacheDatabase db(path);
    QVERIFY(db.init());
    QVERIFY(db.connectDB());
    QSqlQuery query(db.database());
    QVERIFY(query.prepare("INSERT INTO TileSets(name, typeStr, type, numTiles) VALUES(?, 'Retired', ?, 1)"));
    query.addBindValue(setName);
    query.addBindValue(UrlFactory::kRetiredCacheIds.front());
    QVERIFY(query.exec());
}

void QGCCacheWorkerTest::_testRefusedImportNamesTheSetsLeftOut()
{
    const QString importPath = tempFilePath("import.db");
    const QString setName = QStringLiteral("Field Elevation");
    QVERIFY_NO_FAILURE(_createCacheWithRetiredTileSet(importPath, setName));

    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("cache.db"));
    QVERIFY(_startWorker(worker));

    QStringList setsLeftOut;
    QString error;
    QGCImportTileTask* const task = new QGCImportTileTask(importPath, true /* replace */);
    connect(task, &QGCImportTileTask::tilesLeftOut, this, [&setsLeftOut](quint64, const QStringList& names) { setsLeftOut = names; }, Qt::QueuedConnection);
    connect(task, &QGCMapTask::error, this, [&error](QGCMapTask::TaskType, const QString& message) { error = message; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(task));
    QTRY_VERIFY_WITH_TIMEOUT(!error.isEmpty(), TestTimeout::mediumMs());
    QVERIFY2(error.contains(QStringLiteral("no compatible map tiles")), qPrintable(error));
    QCOMPARE(setsLeftOut, QStringList{setName});

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testRetiredTileSetsAreAnnounced()
{
    const QString path = tempFilePath("retired.db");
    const QString setName = QStringLiteral("Field Elevation");
    QVERIFY_NO_FAILURE(_createCacheWithRetiredTileSet(path, setName));

    QGCCacheWorker worker;
    worker.setDatabaseFile(path);
    QSignalSpy announcedSpy(&worker, &QGCCacheWorker::retiredTileSetsDeleted);
    QVERIFY(_startWorker(worker));

    // Opening the cache deleted the set: nothing else tells its user where it went
    QCOMPARE(announcedSpy.count(), 1);
    QCOMPARE(announcedSpy.first().first().toStringList(), QStringList{setName});

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testClearCache()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("clear.db"));
    QVERIFY(_startWorker(worker));

    auto* tile = new QGCCacheTile(QStringLiteral("r1"), QByteArray("data"), QStringLiteral("png"), kTestProviderType);
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));

    auto* clearTask = new QGCClearCacheTask();
    bool cleared = false;
    connect(clearTask, &QGCClearCacheTask::cacheCleared, this, [&]() { cleared = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(clearTask));
    QTRY_VERIFY_WITH_TIMEOUT(cleared, TestTimeout::mediumMs());

    // Verify saved tile is gone
    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("r1"));
    bool fetchError = false;
    connect(fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetchError, TestTimeout::mediumMs());

    QVERIFY(worker.isRunning());

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testStopWhileProcessing()
{
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempFilePath("stop_busy.db"));
    QVERIFY(_startWorker(worker));

    for (int i = 0; i < 100; i++) {
        auto* tile = new QGCCacheTile(QStringLiteral("stop_%1").arg(i), QByteArray(50, 'S'), QStringLiteral("png"), kTestProviderType);
        worker.enqueueTask(new QGCSaveTileTask(tile));
    }

    worker.stop();
    QVERIFY(worker.wait(TestTimeout::mediumMs()));
    QVERIFY(!worker.isRunning());
}

void QGCCacheWorkerTest::_testMapEngineCloseStopsWorkerAndRefusesInit()
{
    const QString databasePath = tempFilePath(QStringLiteral("engine.db"));

    QGCMapEngine engine;
    engine.init(databasePath);
    auto* beforeClose = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(engine.addTask(beforeClose));

    engine.close();
    auto* afterClose = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(!engine.addTask(afterClose));
    afterClose->deleteLater();

    // A map created during application teardown must not restart the worker.
    engine.init(databasePath);
    auto* afterReinit = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(!engine.addTask(afterReinit));
    afterReinit->deleteLater();
}

// Whatever uses the tile cache initializes it through the engine
void QGCCacheWorkerTest::_testMapEngineEnsureInitializedAcceptsTasks()
{
    QGCMapEngine engine;
    auto* beforeInit = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(!engine.addTask(beforeInit));
    beforeInit->deleteLater();

    engine.ensureInitialized();
    auto* afterInit = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(engine.addTask(afterInit));

    // Calling it again keeps the running worker
    engine.ensureInitialized();
    auto* afterSecondCall = new QGCFetchTileTask(QStringLiteral("hash"));
    QVERIFY(engine.addTask(afterSecondCall));

    engine.close();
}

UT_REGISTER_TEST(QGCCacheWorkerTest)
