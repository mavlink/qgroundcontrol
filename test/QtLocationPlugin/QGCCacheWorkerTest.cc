#include "QGCCacheWorkerTest.h"

#include <QtCore/QTemporaryDir>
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
    QVERIFY2(UrlFactory::getQtMapIdFromProviderType(kTestProviderType) != -1,
             ("Provider type '" + kTestProviderType.toLatin1() + "' not available in this build").constData());
}

bool QGCCacheWorkerTest::_startWorker(QGCCacheWorker& worker, int timeoutMs)
{
    bool totalsReceived = false;
    auto conn =
        connect(&worker, &QGCCacheWorker::updateTotals, this, [&]() { totalsReceived = true; }, Qt::QueuedConnection);

    auto* initTask = new QGCMapTask(QGCMapTask::TaskType::taskInit);
    if (!worker.enqueueTask(initTask)) {
        disconnect(conn);
        return false;
    }

    const bool ok = UnitTest::waitForCondition([&]() { return totalsReceived; }, timeoutMs,
                                               QStringLiteral("QGCCacheWorker::updateTotals"));
    disconnect(conn);
    return ok;
}

void QGCCacheWorkerTest::_testStartAndStop()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("start_stop.db"));
    QVERIFY(!worker.isRunning());

    QVERIFY(_startWorker(worker));
    QVERIFY(worker.isRunning());

    worker.stop();
    QVERIFY(worker.wait(TestTimeout::mediumMs()));
    QVERIFY(!worker.isRunning());
}

void QGCCacheWorkerTest::_testEnqueueBeforeInit()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("pre_init.db"));

    auto* task = new QGCFetchTileTask(QStringLiteral("hash"));
    bool errorReceived = false;
    connect(task, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { errorReceived = true; });
    QVERIFY(!worker.enqueueTask(task));
    QVERIFY_TRUE_WAIT(errorReceived, TestTimeout::shortMs());
}

void QGCCacheWorkerTest::_testUpdateTotalsOnInit()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("totals.db"));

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
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("save_fetch.db"));
    QVERIFY(_startWorker(worker));

    auto* tile =
        new QGCCacheTile(QStringLiteral("h1"), QByteArray("tile_data"), QStringLiteral("png"), kTestProviderType);
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));

    // Fetch — FIFO guarantees save completes first
    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("h1"));
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(
        fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(
        fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; },
        Qt::QueuedConnection);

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
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("not_found.db"));
    QVERIFY(_startWorker(worker));

    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("nonexistent"));
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(
        fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(
        fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY(fetched == nullptr);
    QVERIFY(fetchError);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testFetchMapTileMissServesFakeTile()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("map_miss_fake.db"));
    QVERIFY(_startWorker(worker));

    // Cache miss on a valid map provider hash: under unit tests the worker must
    // serve a fake tile instead of erroring, so the map UI never falls back to
    // real network fetches.
    const QString hash = UrlFactory::getTileHash(kTestProviderType, 1, 2, 3);
    auto* fetchTask = new QGCFetchTileTask(hash);
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(
        fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(
        fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; },
        Qt::QueuedConnection);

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
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("elev_miss.db"));
    QVERIFY(_startWorker(worker));

    // An elevation tile cache miss serves a synthetic terrain tile built from the
    // unit test terrain regions, with 0 height everywhere else.
    const QString elevationType = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    const QGeoCoordinate flatCenter = UnitTestTerrainData::flat10Region.center();
    const std::optional<TerrainSample> flatSample = TerrainSample::at(flatCenter);
    QVERIFY(flatSample.has_value());
    const QString hash =
        UrlFactory::getTileHash(elevationType, flatSample->tile().x, flatSample->tile().y, TerrainTile::kZoom);

    auto* fetchTask = new QGCFetchTileTask(hash);
    QGCCacheTile* fetched = nullptr;
    bool fetchError = false;
    connect(
        fetchTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { fetched = t; }, Qt::QueuedConnection);
    connect(
        fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetched || fetchError, TestTimeout::mediumMs());

    QVERIFY2(fetched != nullptr, "Expected synthetic terrain tile on elevation cache miss under unit tests");
    QVERIFY(!fetchError);
    QCOMPARE(fetched->hash, hash);
    QCOMPARE(fetched->type, elevationType);
    QCOMPARE(fetched->format, QStringLiteral("png"));

    const std::optional<TerrainTile> tile = TerrainTile::fromPng(fetched->img);
    QVERIFY(tile.has_value());
    QCOMPARE(flatSample->height([&tile](const TerrainTile::Key&) { return &*tile; }),
             UnitTestTerrainData::Flat10Region::amslElevation);
    delete fetched;

    // A tile far away from the test regions serves 0 heights
    const std::optional<TerrainSample> farSample = TerrainSample::at(QGeoCoordinate(0.005, 0.005));
    QVERIFY(farSample.has_value());
    auto* farTask = new QGCFetchTileTask(
        UrlFactory::getTileHash(elevationType, farSample->tile().x, farSample->tile().y, TerrainTile::kZoom));
    QGCCacheTile* farFetched = nullptr;
    bool farError = false;
    connect(
        farTask, &QGCFetchTileTask::tileFetched, this, [&](QGCCacheTile* t) { farFetched = t; }, Qt::QueuedConnection);
    connect(
        farTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { farError = true; },
        Qt::QueuedConnection);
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
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("tile_sets.db"));
    QVERIFY(_startWorker(worker));

    // Wait for updateTotals after the fetch task completes to know all sets were emitted
    bool taskDone = false;
    auto totalsConn =
        connect(&worker, &QGCCacheWorker::updateTotals, this, [&]() { taskDone = true; }, Qt::QueuedConnection);

    QList<QGCCachedTileSet*> sets;
    auto* fetchTask = new QGCFetchTileSetTask();
    connect(
        fetchTask, &QGCFetchTileSetTask::tileSetFetched, this, [&](QGCCachedTileSet* set) { sets.append(set); },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(taskDone, TestTimeout::mediumMs());
    disconnect(totalsConn);

    QCOMPARE(sets.size(), 1);
    QVERIFY(sets[0]->defaultSet());
    QCOMPARE(sets[0]->name(), QStringLiteral("Default Tile Set"));
    qDeleteAll(sets);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testCreateAndDeleteTileSet()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("create_delete.db"));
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
    connect(
        createTask, &QGCCreateTileSetTask::tileSetSaved, this, [&](QGCCachedTileSet* set) { savedSet = set; },
        Qt::QueuedConnection);
    connect(
        createTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { createError = true; },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(createTask));
    QTRY_VERIFY_WITH_TIMEOUT(savedSet || createError, TestTimeout::mediumMs());
    QVERIFY2(savedSet != nullptr, "Expected tile set to be created");
    QVERIFY(!createError);
    QVERIFY(savedSet->id() != 0);

    // Delete it
    const quint64 setID = savedSet->id();
    auto* deleteTask = new QGCDeleteTileSetTask(setID);
    quint64 deletedID = 0;
    connect(
        deleteTask, &QGCDeleteTileSetTask::tileSetDeleted, this, [&](quint64 id) { deletedID = id; },
        Qt::QueuedConnection);

    QVERIFY(worker.enqueueTask(deleteTask));
    QTRY_VERIFY_WITH_TIMEOUT(deletedID != 0, TestTimeout::mediumMs());
    QCOMPARE(deletedID, setID);

    delete savedSet;

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testPruneCache()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("prune.db"));
    QVERIFY(_startWorker(worker));

    for (int i = 0; i < 10; i++) {
        auto* tile = new QGCCacheTile(QStringLiteral("pr_%1").arg(i), QByteArray(100, 'P'), QStringLiteral("png"),
                                      kTestProviderType);
        QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));
    }

    auto* pruneTask = new QGCPruneCacheTask(500);
    bool pruneDone = false;
    connect(pruneTask, &QGCPruneCacheTask::pruned, this, [&]() { pruneDone = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(pruneTask));
    QTRY_VERIFY_WITH_TIMEOUT(pruneDone, TestTimeout::mediumMs());

    // Trigger totals to verify count decreased
    quint32 remaining = UINT32_MAX;
    auto conn = connect(
        &worker, &QGCCacheWorker::updateTotals, this,
        [&](quint32 tiles, quint64, quint32, quint64) { remaining = tiles; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(new QGCMapTask(QGCMapTask::TaskType::taskInit)));
    QTRY_VERIFY_WITH_TIMEOUT(remaining != UINT32_MAX, TestTimeout::mediumMs());
    disconnect(conn);

    QVERIFY2(remaining < 10,
             qPrintable(QStringLiteral("Expected fewer than 10 tiles after prune, got %1").arg(remaining)));

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testUpdateDataVersion()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("data_version.db"));
    QVERIFY(_startWorker(worker));

    const QString terrain = QStringLiteral("QGC Terrain");
    QVERIFY(worker.enqueueTask(new QGCUpdateDataVersionTask(terrain, QStringLiteral("1.0.0"))));
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(
        new QGCCacheTile(QStringLiteral("terrain"), QByteArray(100, 'T'), QStringLiteral("png"), terrain))));
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(
        new QGCCacheTile(QStringLiteral("imagery"), QByteArray(100, 'I'), QStringLiteral("png"), kTestProviderType))));

    quint32 remaining = UINT32_MAX;
    auto conn = connect(
        &worker, &QGCCacheWorker::updateTotals, this,
        [&](quint32 tiles, quint64, quint32, quint64) { remaining = tiles; }, Qt::QueuedConnection);

    // The cached terrain tile belongs to the version before, so it is discarded
    QList<bool> results;
    for (int update = 0; update < 2; update++) {
        auto* task = new QGCUpdateDataVersionTask(terrain, QStringLiteral("1.0.1"));
        connect(
            task, &QGCUpdateDataVersionTask::versionUpdated, this,
            [&](bool tilesDeleted) { results.append(tilesDeleted); }, Qt::QueuedConnection);
        QVERIFY(worker.enqueueTask(task));
    }
    QTRY_COMPARE_WITH_TIMEOUT(results, (QList<bool>{true, false}), TestTimeout::mediumMs());

    // The totals the offline map page shows follow without a restart
    QTRY_COMPARE_WITH_TIMEOUT(remaining, static_cast<quint32>(1), TestTimeout::mediumMs());
    disconnect(conn);

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testRetiredTileSetsAreAnnounced()
{
    QTemporaryDir tempDir;
    const QString path = tempDir.filePath("retired.db");
    const QString setName = QStringLiteral("Field Elevation");
    {
        // A cache from a build that still had the provider
        QGCTileCacheDatabase db(path);
        QVERIFY(db.init());
        QVERIFY(db.connectDB());
        QSqlQuery query(db.database());
        QVERIFY(query.prepare("INSERT INTO TileSets(name, typeStr, type, numTiles) VALUES(?, 'Retired', ?, 1)"));
        query.addBindValue(setName);
        query.addBindValue(UrlFactory::kRetiredCacheIds.front());
        QVERIFY(query.exec());
    }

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

void QGCCacheWorkerTest::_testResetDatabase()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("reset.db"));
    QVERIFY(_startWorker(worker));

    auto* tile = new QGCCacheTile(QStringLiteral("r1"), QByteArray("data"), QStringLiteral("png"), kTestProviderType);
    QVERIFY(worker.enqueueTask(new QGCSaveTileTask(tile)));

    auto* resetTask = new QGCResetTask();
    bool resetDone = false;
    connect(resetTask, &QGCResetTask::resetCompleted, this, [&]() { resetDone = true; }, Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(resetTask));
    QTRY_VERIFY_WITH_TIMEOUT(resetDone, TestTimeout::mediumMs());

    // Verify saved tile is gone
    auto* fetchTask = new QGCFetchTileTask(QStringLiteral("r1"));
    bool fetchError = false;
    connect(
        fetchTask, &QGCMapTask::error, this, [&](QGCMapTask::TaskType, const QString&) { fetchError = true; },
        Qt::QueuedConnection);
    QVERIFY(worker.enqueueTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(fetchError, TestTimeout::mediumMs());

    QVERIFY(worker.isRunning());

    worker.stop();
    worker.wait(TestTimeout::mediumMs());
}

void QGCCacheWorkerTest::_testStopWhileProcessing()
{
    QTemporaryDir tempDir;
    QGCCacheWorker worker;
    worker.setDatabaseFile(tempDir.filePath("stop_busy.db"));
    QVERIFY(_startWorker(worker));

    for (int i = 0; i < 100; i++) {
        auto* tile = new QGCCacheTile(QStringLiteral("stop_%1").arg(i), QByteArray(50, 'S'), QStringLiteral("png"),
                                      kTestProviderType);
        worker.enqueueTask(new QGCSaveTileTask(tile));
    }

    worker.stop();
    QVERIFY(worker.wait(TestTimeout::mediumMs()));
    QVERIFY(!worker.isRunning());
}

void QGCCacheWorkerTest::_testMapEngineCloseStopsWorkerAndRefusesInit()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString databasePath = tempDir.filePath(QStringLiteral("engine.db"));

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

// GeoMap needs the tile cache without ever creating a QtLocation map, which is what normally initializes it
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

UT_REGISTER_TEST(QGCCacheWorkerTest, TestLabel::Unit)
