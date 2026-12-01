#include "QGCCachedTileSetTest.h"

#include <memory>

#include <QtCore/QBuffer>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QImage>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "Fixtures/CannedNetwork.h"
#include "PropertyTestHelper.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTile.h"
#include "ScriptedTerrainDataMonitor.h"
#include "UnitTestTileGenerator.h"

void QGCCachedTileSetTest::_testConstructorSetsName()
{
    QGCCachedTileSet ts(QStringLiteral("MySet"));
    QCOMPARE(ts.name(), QStringLiteral("MySet"));
}

void QGCCachedTileSetTest::_testDefaultPropertyValues()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    QCOMPARE(ts.totalTileCount(), 0u);
    QCOMPARE(ts.totalTilesSize(), quint64(0));
    QCOMPARE(ts.uniqueTileCount(), 0u);
    QCOMPARE(ts.uniqueTileSize(), quint64(0));
    QCOMPARE(ts.savedTileCount(), 0u);
    QCOMPARE(ts.savedTileSize(), quint64(0));
    QCOMPARE(ts.errorCount(), 0u);

    QCOMPARE(ts.topleftLat(), 0.);
    QCOMPARE(ts.topleftLon(), 0.);
    QCOMPARE(ts.bottomRightLat(), 0.);
    QCOMPARE(ts.bottomRightLon(), 0.);

    QCOMPARE(ts.minZoom(), 3);
    QCOMPARE(ts.maxZoom(), 3);
    QCOMPARE(ts.id(), quint64(0));

    QCOMPARE(ts.type(), QStringLiteral("Invalid"));
    QVERIFY(ts.mapTypeStr().isEmpty());

    QVERIFY(!ts.defaultSet());
    QVERIFY(!ts.deleting());
    QVERIFY(!ts.downloading());
    QVERIFY(!ts.selected());
    QVERIFY(!ts.creationDate().isValid());

    QVERIFY(ts.complete());
}

void QGCCachedTileSetTest::_testSetMapTypeStr()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    ts.setMapTypeStr(QStringLiteral("Google Satellite"));
    QCOMPARE(ts.mapTypeStr(), QStringLiteral("Google Satellite"));
}

void QGCCachedTileSetTest::_testSetCoordinates()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    ts.setTopleftLat(47.5);
    ts.setTopleftLon(-122.3);
    ts.setBottomRightLat(47.4);
    ts.setBottomRightLon(-122.2);

    QCOMPARE(ts.topleftLat(), 47.5);
    QCOMPARE(ts.topleftLon(), -122.3);
    QCOMPARE(ts.bottomRightLat(), 47.4);
    QCOMPARE(ts.bottomRightLon(), -122.2);
}

void QGCCachedTileSetTest::_testSetZoomAndMetadata()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    ts.setMinZoom(5);
    ts.setMaxZoom(15);
    QCOMPARE(ts.minZoom(), 5);
    QCOMPARE(ts.maxZoom(), 15);

    ts.setId(42);
    QCOMPARE(ts.id(), quint64(42));

    ts.setType(QStringLiteral("Satellite"));
    QCOMPARE(ts.type(), QStringLiteral("Satellite"));

    const QDateTime now = QDateTime::currentDateTimeUtc();
    ts.setCreationDate(now);
    QCOMPARE(ts.creationDate(), now);

    ts.setDefaultSet(true);
    QVERIFY(ts.defaultSet());
}

void QGCCachedTileSetTest::_testSetTotalTileCountEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::totalTileCountChanged,
                         &QGCCachedTileSet::setTotalTileCount,
                         &QGCCachedTileSet::totalTileCount, 100u);
}

void QGCCachedTileSetTest::_testSetTotalTileSizeEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::totalTilesSizeChanged,
                         &QGCCachedTileSet::setTotalTileSize,
                         &QGCCachedTileSet::totalTilesSize, quint64(1024 * 1024));
}

void QGCCachedTileSetTest::_testSetSavedCountAndSizeEmitSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::savedTileCountChanged,
                         &QGCCachedTileSet::setSavedTileCount,
                         &QGCCachedTileSet::savedTileCount, 50u);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::savedTileSizeChanged,
                         &QGCCachedTileSet::setSavedTileSize,
                         &QGCCachedTileSet::savedTileSize, quint64(2048));
}

void QGCCachedTileSetTest::_testSetUniqueCountAndSizeEmitSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::uniqueTileCountChanged,
                         &QGCCachedTileSet::setUniqueTileCount,
                         &QGCCachedTileSet::uniqueTileCount, 25u);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::uniqueTileSizeChanged,
                         &QGCCachedTileSet::setUniqueTileSize,
                         &QGCCachedTileSet::uniqueTileSize, quint64(4096));
}

void QGCCachedTileSetTest::_testSetNameEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("original"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::nameChanged,
                         &QGCCachedTileSet::setName,
                         &QGCCachedTileSet::name, QStringLiteral("renamed"));
}

void QGCCachedTileSetTest::_testSetStateEmitsSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::deletingChanged,
                         &QGCCachedTileSet::setDeleting,
                         &QGCCachedTileSet::deleting, true);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::downloadingChanged,
                         &QGCCachedTileSet::setDownloading,
                         &QGCCachedTileSet::downloading, true);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::errorCountChanged,
                         &QGCCachedTileSet::setErrorCount,
                         &QGCCachedTileSet::errorCount, 3u);
}

void QGCCachedTileSetTest::_testSetterNoSignalOnSameValue()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    ts.setTotalTileCount(10);
    ts.setSavedTileCount(5);
    ts.setTotalTileSize(1000);
    ts.setSavedTileSize(500);
    ts.setUniqueTileCount(8);
    ts.setUniqueTileSize(800);
    ts.setDeleting(true);
    ts.setDownloading(true);
    ts.setErrorCount(2);
    ts.setName(QStringLiteral("other"));
    ts.setSelected(true);

    QSignalSpy totalCountSpy(&ts, &QGCCachedTileSet::totalTileCountChanged);
    QSignalSpy savedCountSpy(&ts, &QGCCachedTileSet::savedTileCountChanged);
    QSignalSpy totalSizeSpy(&ts, &QGCCachedTileSet::totalTilesSizeChanged);
    QSignalSpy savedSizeSpy(&ts, &QGCCachedTileSet::savedTileSizeChanged);
    QSignalSpy uniqueCountSpy(&ts, &QGCCachedTileSet::uniqueTileCountChanged);
    QSignalSpy uniqueSizeSpy(&ts, &QGCCachedTileSet::uniqueTileSizeChanged);
    QSignalSpy deletingSpy(&ts, &QGCCachedTileSet::deletingChanged);
    QSignalSpy downloadingSpy(&ts, &QGCCachedTileSet::downloadingChanged);
    QSignalSpy errorSpy(&ts, &QGCCachedTileSet::errorCountChanged);
    QSignalSpy nameSpy(&ts, &QGCCachedTileSet::nameChanged);
    QSignalSpy selectedSpy(&ts, &QGCCachedTileSet::selectedChanged);

    ts.setTotalTileCount(10);
    ts.setSavedTileCount(5);
    ts.setTotalTileSize(1000);
    ts.setSavedTileSize(500);
    ts.setUniqueTileCount(8);
    ts.setUniqueTileSize(800);
    ts.setDeleting(true);
    ts.setDownloading(true);
    ts.setErrorCount(2);
    ts.setName(QStringLiteral("other"));
    ts.setSelected(true);

    QCOMPARE(totalCountSpy.count(), 0);
    QCOMPARE(savedCountSpy.count(), 0);
    QCOMPARE(totalSizeSpy.count(), 0);
    QCOMPARE(savedSizeSpy.count(), 0);
    QCOMPARE(uniqueCountSpy.count(), 0);
    QCOMPARE(uniqueSizeSpy.count(), 0);
    QCOMPARE(deletingSpy.count(), 0);
    QCOMPARE(downloadingSpy.count(), 0);
    QCOMPARE(errorSpy.count(), 0);
    QCOMPARE(nameSpy.count(), 0);
    QCOMPARE(selectedSpy.count(), 0);
}

void QGCCachedTileSetTest::_testCompleteWhenDefaultSet()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    ts.setTotalTileCount(100);
    ts.setSavedTileCount(0);
    QVERIFY(!ts.complete());

    ts.setDefaultSet(true);
    QVERIFY(ts.complete());
}

void QGCCachedTileSetTest::_testCompleteWhenAllSaved()
{
    QGCCachedTileSet ts(QStringLiteral("test"));

    ts.setTotalTileCount(100);
    ts.setSavedTileCount(99);
    QVERIFY(!ts.complete());

    ts.setSavedTileCount(100);
    QVERIFY(ts.complete());

    ts.setSavedTileCount(101);
    QVERIFY(ts.complete());
}

void QGCCachedTileSetTest::_testSetSelectedEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QSignalSpy spy(&ts, &QGCCachedTileSet::selectedChanged);

    ts.setSelected(true);
    QCOMPARE(spy.count(), 1);
    QVERIFY(ts.selected());

    ts.setSelected(true);
    QCOMPARE(spy.count(), 1);

    ts.setSelected(false);
    QCOMPARE(spy.count(), 2);
    QVERIFY(!ts.selected());
}

void QGCCachedTileSetTest::_testPendingTileIsRequestedFromItsOwnProvider()
{
    // QGC Terrain is the provider whose cache id and map id differ: a provider ahead of it in
    // the list was removed. Passing one id where the other belongs asks another provider, or none.
    const QString terrain = QStringLiteral("QGC Terrain");
    QVERIFY(UrlFactory::cacheIdFromProviderType(terrain) != UrlFactory::getQtMapIdFromProviderType(terrain));

    QGCTile tile;
    tile.type = UrlFactory::cacheIdFromProviderType(terrain);
    tile.x = 1308;
    tile.y = 2865;
    tile.z = 13;
    QCOMPARE(QGCCachedTileSet::downloadRequest(tile).url(), UrlFactory::getTileURL(terrain, 1308, 2865, 13));
}

void QGCCachedTileSetTest::_testDownloadWaitsForTheDataVersionCheck_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<bool>("waits");
    QTest::addColumn<bool>("checkSucceeds");
    QTest::addColumn<bool>("cancelled");

    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    QTest::newRow("terrain, the check succeeds") << terrain << true << true << false;
    QTest::newRow("terrain, the check fails") << terrain << true << false << false;
    QTest::newRow("terrain, cancelled before the check fails") << terrain << true << false << true;
    // Imagery is not replaced in place on its server: it has no version to wait for
    QTest::newRow("imagery") << QStringLiteral("Bing Road") << false << false << false;
}

void QGCCachedTileSetTest::_testDownloadWaitsForTheDataVersionCheck()
{
    QFETCH(QString, type);
    QFETCH(bool, waits);
    QFETCH(bool, checkSucceeds);
    QFETCH(bool, cancelled);

    getQGCMapEngine()->ensureInitialized();
    // QGC has just started: the published data version is still being asked for
    ScriptedTerrainDataMonitor monitor;
    // In no tile cache, so with nothing to download: its download ends as soon as it may begin
    QGCCachedTileSet tileSet(QStringLiteral("Waiting"));
    tileSet.setType(type);
    tileSet.setDataMonitor(&monitor);
    // The tile cache has answered every task queued so far once it answers this one
    const auto waitForTileCache = []() {
        bool answered = false;
        QObject receiver;
        QGCGetTileDownloadListTask* const task = new QGCGetTileDownloadListTask(UINT64_MAX, 1);
        (void) connect(task, &QGCGetTileDownloadListTask::tileListFetched, &receiver,
                       [&answered](const QQueue<QGCTile*>& tiles) {
                           qDeleteAll(tiles);
                           answered = true;
                       });
        return getQGCMapEngine()->addTask(task) &&
               UnitTest::waitForCondition([&answered]() { return answered; }, TestTimeout::mediumMs(),
                                          QStringLiteral("tile cache answered"));
    };

    // What a download that saved nothing ends with
    ignoreLogMessage("QtLocationPlugin.QGCCachedTileSet", QtWarningMsg,
                     QRegularExpression(QStringLiteral("_savedTileCount=0")));

    tileSet.createDownloadTask();
    QVERIFY(waitForTileCache());
    QCOMPARE(monitor.fetchCount, waits ? 1 : 0);
    // Fetched before the check, a tile would be saved as one of the version the cache has
    // recorded, which the check may be about to find replaced
    QCOMPARE(tileSet.downloading(), waits);
    if (!waits) {
        return;
    }

    if (checkSucceeds) {
        monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
        QTRY_VERIFY_WITH_TIMEOUT(!tileSet.downloading(), TestTimeout::mediumMs());
    } else if (cancelled) {
        // A download its user gave up on has nothing left to explain
        tileSet.cancelDownloadTask();
        static int appMessages;
        static QtMessageHandler previousHandler;
        appMessages = 0;
        previousHandler =
            qInstallMessageHandler([](QtMsgType msgType, const QMessageLogContext& context, const QString& message) {
                if (qstrcmp(context.category, "API.QGCApplication.AppMessage") == 0) {
                    appMessages++;
                }
                previousHandler(msgType, context, message);
            });
        monitor.answerHeldCheck(std::nullopt);
        (void) qInstallMessageHandler(previousHandler);
        QVERIFY(!tileSet.downloading());
        QCOMPARE(appMessages, 0);
    } else {
        // Nothing would tell the user why a set they asked for stays empty
        expectAppMessage(QRegularExpression(QStringLiteral("Terrain Not Downloaded.*Waiting.*did not start")));
        monitor.answerHeldCheck(std::nullopt);
        verifyExpectedLogMessage();
        QVERIFY(!tileSet.downloading());
        QVERIFY(waitForTileCache());
    }
}

void QGCCachedTileSetTest::_testUnusableTileIsCountedAsAnError_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("warning");

    // What a captive portal answers in place of every tile, with HTTP 200. Saved as terrain, it
    // would leave a set that reports itself complete and holds no heights.
    QTest::newRow("a sign-in page") << QByteArrayLiteral("<html>Sign in to continue</html>")
                                    << QStringLiteral("Failed to Serialize Terrain Tile");
    QTest::newRow("an empty body") << QByteArray() << QStringLiteral("Empty Image");

    // GeoMap decodes neither of these: a set holding them must not report itself complete
    const QByteArray tile =
        UnitTestTileGenerator::syntheticTerrariumTileData(1, 1, QGCTerrainElevationProvider::kMaxZoom);
    QTest::newRow("a truncated tile") << tile.left(tile.size() / 2)
                                      << QStringLiteral("Failed to Serialize Terrain Tile");
    QByteArray smallTile;
    QBuffer buffer(&smallTile);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(QImage(128, 128, QImage::Format_RGB32).save(&buffer, "PNG"));
    QTest::newRow("a tile of another size") << smallTile << QStringLiteral("Failed to Serialize Terrain Tile");
}

void QGCCachedTileSetTest::_testUnusableTileIsCountedAsAnError()
{
    QFETCH(QByteArray, body);
    QFETCH(QString, warning);

    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    getQGCMapEngine()->ensureInitialized();
    QGCCachedTileSet tileSet(QStringLiteral("Unusable"));

    expectLogMessage("QtLocationPlugin.QGCCachedTileSet", QtWarningMsg, QRegularExpression(warning));
    tileSet.tileDownloaded(UrlFactory::getTileHash(terrain, 1, 1, QGCTerrainElevationProvider::kMaxZoom), body);
    verifyExpectedLogMessage();

    QCOMPARE(tileSet.errorCount(), static_cast<quint32>(1));
    QCOMPARE(tileSet.savedTileCount(), static_cast<quint32>(0));
}

void QGCCachedTileSetTest::_testCancelBeforeTheTileListArrivesEndsTheDownload()
{
    getQGCMapEngine()->ensureInitialized();
    // An imagery set, with no data version to wait for. In no tile cache: its list of tiles to
    // download comes back empty.
    QGCCachedTileSet tileSet(QStringLiteral("Cancelled"));
    tileSet.setType(QStringLiteral("Bing Road"));

    tileSet.createDownloadTask();
    QVERIFY(tileSet.downloading());

    // The tile cache has yet to answer with the list, and no reply is outstanding to end the
    // download: left as downloading, the set would never offer to resume
    tileSet.cancelDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet.downloading(), TestTimeout::mediumMs());
}

void QGCCachedTileSetTest::_testStopDownloadAbortsOutstandingReplies()
{
    getQGCMapEngine()->ensureInitialized();

    // An imagery set (no data version to wait for) whose download list holds one tile
    const QString type = QStringLiteral("Bing Road");
    QGCCachedTileSet* const tileSet = new QGCCachedTileSet(QStringLiteral("Stopped"));
    tileSet->setMapTypeStr(type);
    tileSet->setType(type);
    tileSet->setTopleftLat(10.021);
    tileSet->setTopleftLon(10.02);
    tileSet->setBottomRightLat(10.02);
    tileSet->setBottomRightLon(10.021);
    tileSet->setMinZoom(13);
    tileSet->setMaxZoom(13);
    tileSet->setTotalTileCount(1);

    bool saved = false;
    QGCCreateTileSetTask* const createTask = new QGCCreateTileSetTask(tileSet);
    (void) connect(createTask, &QGCCreateTileSetTask::tileSetSaved, this, [&saved]() { saved = true; });
    QVERIFY(getQGCMapEngine()->addTask(createTask));
    QVERIFY(waitForCondition([&saved]() { return saved; }, TestTimeout::mediumMs(), QStringLiteral("tile set saved")));
    // Saved: the tile set is no longer the task's to delete
    const std::unique_ptr<QGCCachedTileSet> guard(tileSet);

    // Left in the tile cache, the set would keep the next run in this process from creating it
    const auto deleteFromCache = qScopeGuard([tileSet]() {
        bool deleted = false;
        QObject receiver;
        QGCDeleteTileSetTask* const deleteTask = new QGCDeleteTileSetTask(tileSet->id());
        (void) connect(deleteTask, &QGCDeleteTileSetTask::tileSetDeleted, &receiver, [&deleted]() { deleted = true; });
        if (getQGCMapEngine()->addTask(deleteTask)) {
            (void) QTest::qWaitFor([&deleted]() { return deleted; }, TestTimeout::mediumMs());
        }
    });

    CannedNetworkAccessManager server;
    server.holdReplies = true;
    // The first bytes of a PNG: a body the set would save
    server.body = QByteArray(
        "\x89\x50\x4E\x47\x0D\x0A\x1A\x0A"
        "tile",
        12);
    tileSet->setNetworkManager(&server);
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount >= 1, TestTimeout::mediumMs());
    QVERIFY(tileSet->downloading());

    // As before the row of a set about to be deleted is dropped
    const QPointer<CannedNetworkReply> reply(server.replies.at(0));
    tileSet->stopDownload();
    QVERIFY(!tileSet->downloading());

    // The reply answers all the same, as one that was already on its way would: its tile is not
    // saved, which the cache would do after the row is gone, and nothing counts as an error
    QVERIFY(!reply.isNull());
    reply->finishNormally();
    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(0));
    QCOMPARE(tileSet->errorCount(), static_cast<quint32>(0));
    QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), TestTimeout::shortMs());
}

UT_REGISTER_TEST(QGCCachedTileSetTest, TestLabel::Unit)
