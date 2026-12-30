#include "QGCCachedTileSetTest.h"

#include <memory>

#include <QtCore/QBuffer>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QImage>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "ElevationMapProvider.h"
#include "Fact.h"
#include "Fixtures/CannedNetwork.h"
#include "MBTilesTestFile.h"
#include "ManualScheduler.h"
#include "PropertyTestHelper.h"
#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCSqlHelper.h"
#include "QGCTile.h"
#include "ScriptedTerrainDataMonitor.h"
#include "SettingsManager.h"
#include "TileImageSource.h"
#include "TileServerPauses.h"
#include "UnitTestTileGenerator.h"

namespace {

const QString kPendingTileSetType = QStringLiteral("Bing Road");

/// An image the set would save, other than the one of the tile generator
QByteArray savedTileBody()
{
    return QByteArray::fromHex(MBTilesTestFile::imageHex().toLatin1());
}

/// More than a download asks for at once
constexpr int kTilesPastTheFirstRequests = 7;

/// An imagery tile set (no data version to wait for) in the tile cache, whose download list holds one tile of each
/// zoom level from 13
class PendingTileSet
{
public:
    explicit PendingTileSet(const QString& name, int tileCount = 1, const QString& type = kPendingTileSetType)
        : _tileSet(new QGCCachedTileSet(name))
    {
        getQGCMapEngine()->ensureInitialized();
        _tileSet->setMapTypeStr(type);
        _tileSet->setType(type);
        _tileSet->setTopleftLat(10.02);
        _tileSet->setTopleftLon(10.02);
        _tileSet->setBottomRightLat(10.02);
        _tileSet->setBottomRightLon(10.02);
        _tileSet->setMinZoom(13);
        _tileSet->setMaxZoom(12 + tileCount);
        _tileSet->setTotalTileCount(static_cast<quint32>(tileCount));

        bool saved = false;
        QObject receiver;
        QGCCreateTileSetTask* const createTask = new QGCCreateTileSetTask(_tileSet);
        (void) QObject::connect(createTask, &QGCCreateTileSetTask::tileSetSaved, &receiver, [&saved]() { saved = true; });
        if (!getQGCMapEngine()->addTask(createTask)) {
            _tileSet = nullptr;
            createTask->deleteLater();  // deletes the tile set it did not save
            return;
        }
        // Once saved, the tile set is no longer the task's to delete
        if (!UnitTest::waitForCondition([&saved]() { return saved; }, TestTimeout::mediumMs(), QStringLiteral("tile set saved"))) {
            _tileSet = nullptr;
        }
    }

    ~PendingTileSet()
    {
        if (!_tileSet) {
            return;
        }
        // Left in the tile cache, the set would keep the next run in this process from creating it
        bool deleted = false;
        QObject receiver;
        QGCDeleteTileSetTask* const deleteTask = new QGCDeleteTileSetTask(_tileSet->id());
        (void) QObject::connect(deleteTask, &QGCDeleteTileSetTask::tileSetDeleted, &receiver, [&deleted]() { deleted = true; });
        if (getQGCMapEngine()->addTask(deleteTask)) {
            (void) QTest::qWaitFor([&deleted]() { return deleted; }, TestTimeout::mediumMs());
        }
        delete _tileSet;
    }

    Q_DISABLE_COPY_MOVE(PendingTileSet)

    explicit operator bool() const { return _tileSet != nullptr; }

    QGCCachedTileSet* operator->() const { return _tileSet; }

private:
    QGCCachedTileSet* _tileSet = nullptr;
};

}  // namespace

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
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::totalTileCountChanged, &QGCCachedTileSet::setTotalTileCount, &QGCCachedTileSet::totalTileCount, 100u);
}

void QGCCachedTileSetTest::_testSetTotalTileSizeEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::totalTilesSizeChanged, &QGCCachedTileSet::setTotalTileSize, &QGCCachedTileSet::totalTilesSize, quint64(1024 * 1024));
}

void QGCCachedTileSetTest::_testSetSavedCountAndSizeEmitSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::savedTileCountChanged, &QGCCachedTileSet::setSavedTileCount, &QGCCachedTileSet::savedTileCount, 50u);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::savedTileSizeChanged, &QGCCachedTileSet::setSavedTileSize, &QGCCachedTileSet::savedTileSize, quint64(2048));
}

void QGCCachedTileSetTest::_testSetUniqueCountAndSizeEmitSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::uniqueTileCountChanged, &QGCCachedTileSet::setUniqueTileCount, &QGCCachedTileSet::uniqueTileCount, 25u);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::uniqueTileSizeChanged, &QGCCachedTileSet::setUniqueTileSize, &QGCCachedTileSet::uniqueTileSize, quint64(4096));
}

void QGCCachedTileSetTest::_testSetNameEmitsSignal()
{
    QGCCachedTileSet ts(QStringLiteral("original"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::nameChanged, &QGCCachedTileSet::setName, &QGCCachedTileSet::name, QStringLiteral("renamed"));
}

void QGCCachedTileSetTest::_testSetStateEmitsSignals()
{
    QGCCachedTileSet ts(QStringLiteral("test"));
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::deletingChanged, &QGCCachedTileSet::setDeleting, &QGCCachedTileSet::deleting, true);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::downloadingChanged, &QGCCachedTileSet::setDownloading, &QGCCachedTileSet::downloading, true);
    QVERIFY_PROPERTY_SET(&ts, &QGCCachedTileSet::errorCountChanged, &QGCCachedTileSet::setErrorCount, &QGCCachedTileSet::errorCount, 3u);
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
    QVERIFY(UrlFactory::cacheIdFromProviderType(terrain) != UrlFactory::getMapIdFromProviderType(terrain));

    QGCTile tile;
    tile.type = UrlFactory::cacheIdFromProviderType(terrain);
    tile.x = 1308;
    tile.y = 2865;
    tile.z = 13;
    QCOMPARE(QGCCachedTileSet::downloadRequest(tile).url(), UrlFactory::getTileURL(terrain, 1308, 2865, 13));
}

void QGCCachedTileSetTest::_testSetOfAMapThatForbidsDownloadsStartsNone()
{
    // As earlier versions left them, with tiles still to download
    QGCCachedTileSet tileSet(QStringLiteral("test"));
    tileSet.setType(QStringLiteral("OpenStreetMap"));
    tileSet.setTotalTileCount(1);

    expectLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(QStringLiteral("must not be downloaded")));
    tileSet.resumeDownloadTask();
    verifyExpectedLogMessage();
    QVERIFY(!tileSet.downloading());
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
        (void) connect(task, &QGCGetTileDownloadListTask::tileListFetched, &receiver, [&answered](const QQueue<QGCTile*>& tiles) {
            qDeleteAll(tiles);
            answered = true;
        });
        return getQGCMapEngine()->addTask(task) && UnitTest::waitForCondition([&answered]() { return answered; }, TestTimeout::mediumMs(), QStringLiteral("tile cache answered"));
    };

    // What a download that saved nothing ends with
    ignoreLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(QStringLiteral("_savedTileCount=0")));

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
        previousHandler = qInstallMessageHandler([](QtMsgType msgType, const QMessageLogContext& context, const QString& message) {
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
    QTest::addColumn<QString>("type");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("warning");

    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    const QByteArray image = savedTileBody();
    QTest::newRow("a truncated image") << kPendingTileSetType << image.left(image.size() / 2) << QStringLiteral("Damaged image");

    // What a captive portal answers in place of every tile, with HTTP 200. Saved as terrain, it
    // would leave a set that reports itself complete and holds no heights.
    QTest::newRow("a sign-in page") << terrain << QByteArrayLiteral("<html>Sign in to continue</html>") << QStringLiteral("Failed to Serialize Terrain Tile");
    QTest::newRow("an empty body") << terrain << QByteArray() << QStringLiteral("Empty Image");

    // GeoMap decodes neither of these: a set holding them must not report itself complete
    const QByteArray tile = UnitTestTileGenerator::syntheticTerrariumTileData(1, 1, QGCTerrainElevationProvider::kMaxZoom);
    QTest::newRow("a truncated tile") << terrain << tile.left(tile.size() / 2) << QStringLiteral("Failed to Serialize Terrain Tile");
    QByteArray smallTile;
    QBuffer buffer(&smallTile);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(QImage(128, 128, QImage::Format_RGB32).save(&buffer, "PNG"));
    QTest::newRow("a tile of another size") << terrain << smallTile << QStringLiteral("Failed to Serialize Terrain Tile");
}

void QGCCachedTileSetTest::_testUnusableTileIsCountedAsAnError()
{
    QFETCH(QString, type);
    QFETCH(QByteArray, body);
    QFETCH(QString, warning);

    getQGCMapEngine()->ensureInitialized();
    QGCCachedTileSet tileSet(QStringLiteral("Unusable"));

    expectLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(warning));
    const QString hash = UrlFactory::getTileHash(type, 1, 1, QGCTerrainElevationProvider::kMaxZoom);
    tileSet.tileDownloaded(hash, body);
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
    QVERIFY(!tileSet.downloading());
}

void QGCCachedTileSetTest::_testResumedDownloadAsksForEachTileOnce()
{
    CannedNetworkAccessManager server;
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Resumed"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    // The list of the cancelled download is still to arrive, and the resumed one gets the same tile
    tileSet->createDownloadTask();
    tileSet->cancelDownloadTask();
    tileSet->resumeDownloadTask();
    QVERIFY(tileSet->downloading());
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    QCOMPARE(server.requestCount, 1);
    QCOMPARE(tileSet->savedTileCount(), 1U);
    QVERIFY(tileSet->complete());
}

void QGCCachedTileSetTest::_testCancelAbortsOutstandingReplies()
{
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Aborted"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount >= 1, TestTimeout::mediumMs());
    QVERIFY(tileSet->downloading());

    const QPointer<CannedNetworkReply> reply(server.replies.at(0));
    tileSet->cancelDownloadTask();
    QVERIFY(!tileSet->downloading());

    // The reply answers all the same, as one that was already on its way would: its tile is not
    // saved, as the set may be about to be deleted, and nothing counts as an error
    QVERIFY(!reply.isNull());
    reply->finishNormally();
    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(0));
    QCOMPARE(tileSet->errorCount(), static_cast<quint32>(0));
    QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), TestTimeout::shortMs());
}

void QGCCachedTileSetTest::_testTileIsSavedAsOneOfTheSourceItWasAskedFrom()
{
    const QString type = QStringLiteral("CustomURL Custom");
    Fact* const customUrl = SettingsManager::instance()->appSettings()->customURL();
    customUrl->setRawValue(QStringLiteral("https://a.example/{z}/{x}/{y}.png"));
    const auto cachedTile = [](const QString& hash) {
        QByteArray image;
        QGCFetchTileTask* const task = new QGCFetchTileTask(hash);
        (void) QObject::connect(task, &QGCFetchTileTask::tileFetched, task, [&image](QGCCacheTile* tile) {
            image = tile->img;
            delete tile;
        });
        return getQGCMapEngine()->addTask(task) && UnitTestTileGenerator::waitForTileCache() ? image : QByteArray();
    };

    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Changed Source"), kTilesPastTheFirstRequests, type);
    QVERIFY(tileSet);
    const int x = UrlFactory::long2tileX(type, 10.02, 13);
    const int y = UrlFactory::lat2tileY(type, 10.02, 13);
    const QString hashOfA = UrlFactory::getTileHash(type, x, y, 13);
    tileSet->setNetworkManager(&server);
    tileSet->createDownloadTask();
    QTRY_COMPARE_WITH_TIMEOUT(server.requestCount, kTilesPastTheFirstRequests - 1, TestTimeout::mediumMs());

    customUrl->setRawValue(QStringLiteral("https://b.example/{z}/{x}/{y}.png"));
    expectAppMessage(QRegularExpression(QStringLiteral("Map Download Paused.*Changed Source")));
    server.replies.at(0)->finishNormally();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!tileSet->complete());
    QTRY_COMPARE_WITH_TIMEOUT(tileSet->savedTileCount(), 1U, TestTimeout::mediumMs());

    // The tile generator answers for a tile that the cache does not have
    QCOMPARE(cachedTile(hashOfA), savedTileBody());
    QCOMPARE_NE(cachedTile(UrlFactory::getTileHash(type, x, y, 13)), savedTileBody());

    server.holdReplies = false;
    expectAppMessage(QRegularExpression(QStringLiteral("Map Download Paused.*Changed Source")));
    tileSet->resumeDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(server.requestCount, kTilesPastTheFirstRequests - 1);

    customUrl->setRawValue(QStringLiteral("https://a.example/{z}/{x}/{y}.png"));
    tileSet->resumeDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(tileSet->complete(), TestTimeout::mediumMs());
    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(kTilesPastTheFirstRequests));
    for (const QUrl& request : std::as_const(server.requests)) {
        QCOMPARE(request.host(), QStringLiteral("a.example"));
    }
}

void QGCCachedTileSetTest::_testFailedTileIsAskedForAgain_data()
{
    QTest::addColumn<QList<int>>("httpStatuses");  // of the answers in turn; 0 for a lost connection
    QTest::addColumn<int>("savedTiles");

    // As many as each row lists are asked for, and no more
    QTest::newRow("it arrives in the end") << QList<int>{500, 0, 200} << 1;
    QTest::newRow("it keeps failing") << QList<int>{500, 0, 500} << 0;
    QTest::newRow("the server does not have it") << QList<int>{404} << 0;
}

void QGCCachedTileSetTest::_testFailedTileIsAskedForAgain()
{
    QFETCH(QList<int>, httpStatuses);
    QFETCH(int, savedTiles);

    CannedNetworkAccessManager server;
    for (const int httpStatus : std::as_const(httpStatuses)) {
        CannedAnswer answer;
        answer.httpStatus = httpStatus;
        if (httpStatus == 200) {
            answer.body = savedTileBody();
        } else if (httpStatus == 404) {
            answer.error = QNetworkReply::ContentNotFoundError;
        } else {
            answer.error = (httpStatus == 0) ? QNetworkReply::RemoteHostClosedError : QNetworkReply::InternalServerError;
        }
        server.answers.append(answer);
    }
    const PendingTileSet tileSet(QStringLiteral("Failing"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    if (savedTiles == 0) {
        const bool missing = (httpStatuses.constLast() == 404);
        expectLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(missing ? QStringLiteral("has none of the tiles") : QStringLiteral("Error:")));
    }
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    if (savedTiles == 0) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(server.requestCount, httpStatuses.count());
    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(savedTiles));
    QCOMPARE(tileSet->errorCount(), static_cast<quint32>(1 - savedTiles));
}

void QGCCachedTileSetTest::_testSetIsCompleteWithoutTheTilesTheServerDoesNotHave()
{
    const QString type = QStringLiteral("CustomURL Custom");
    Fact* const url = SettingsManager::instance()->appSettings()->customURL();
    const auto restore = qScopeGuard([url, original = url->rawValue()]() { url->setRawValue(original); });
    url->setRawValue(QStringLiteral("https://original.example/{z}/{x}/{y}"));
    CannedNetworkAccessManager server;
    const QByteArray parent = UnitTestTileGenerator::syntheticImageTileData();
    server.bodyForUrl = [parent](const QUrl& request) { return request.path().startsWith(QStringLiteral("/13/")) ? parent : QByteArray(); };
    const PendingTileSet tileSet(QStringLiteral("Missing"), 2, type);
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    url->setRawValue(QStringLiteral("https://download.example/{z}/{x}/{y}"));
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    QCOMPARE(server.requestCount, 2);
    QCOMPARE(tileSet->errorCount(), 0U);
    QCOMPARE(tileSet->savedTileCount(), 1U);
    QVERIFY(tileSet->complete());

    // Also the next time that the sets are read from the cache
    std::unique_ptr<QGCCachedTileSet> cachedSet;
    QGCFetchTileSetTask* const fetchTask = new QGCFetchTileSetTask();
    (void) connect(fetchTask, &QGCFetchTileSetTask::tileSetFetched, this, [&cachedSet, id = tileSet->id()](QGCCachedTileSet* fetched) {
        std::unique_ptr<QGCCachedTileSet> owned(fetched);
        if (owned->id() == id) {
            cachedSet = std::move(owned);
        }
    });
    QVERIFY(getQGCMapEngine()->addTask(fetchTask));
    QTRY_VERIFY_WITH_TIMEOUT(cachedSet, TestTimeout::mediumMs());
    QCOMPARE(cachedSet->totalTileCount(), 1U);
    QVERIFY(cachedSet->complete());

    // Without a connection, a map shows the child's part of the saved parent.
    const TileMath::TileKey child{UrlFactory::long2tileX(type, 10.02, 14), UrlFactory::lat2tileY(type, 10.02, 14), 14};
    const QImage partOfParent = TileImageSource::imageWithin(QImage::fromData(parent), TileMath::ancestorAtZoom(child, 13), child);
    CannedNetworkAccessManager offline;
    offline.answers = {CannedAnswer{.error = QNetworkReply::HostNotFoundError}};
    TileImageSource offlineSource(type, nullptr, &offline);
    QSignalSpy offlineReady(&offlineSource, &TileImageSource::tileImageReady);
    offlineSource.requestTileImage(child);
    QTRY_COMPARE_WITH_TIMEOUT(offlineReady.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(offlineReady.first().at(1).value<QImage>(), partOfParent);

    // So does one whose server still does not have it, which is asked only once.
    CannedNetworkAccessManager unchanged;
    TileImageSource unchangedSource(type, nullptr, &unchanged);
    QSignalSpy unchangedReady(&unchangedSource, &TileImageSource::tileImageReady);
    for (int request = 1; request <= 2; request++) {
        unchangedSource.requestTileImage(child);
        QTRY_COMPARE_WITH_TIMEOUT(unchangedReady.count(), request, TestTimeout::mediumMs());
        QCOMPARE(unchangedReady.last().at(1).value<QImage>(), partOfParent);
        QCOMPARE(unchanged.requestCount, 1);
    }

    // The server has it by now.
    CannedNetworkAccessManager recovered;
    recovered.body = parent;
    TileImageSource recoveredSource(type, nullptr, &recovered);
    QSignalSpy recoveredReady(&recoveredSource, &TileImageSource::tileImageReady);
    recoveredSource.requestTileImage(child);
    QTRY_COMPARE_WITH_TIMEOUT(recoveredReady.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(recoveredReady.first().at(1).value<QImage>(), QImage::fromData(parent));

    // That filled the gap in the cache, also for the map that was open before.
    unchangedSource.requestTileImage(child);
    QTRY_COMPARE_WITH_TIMEOUT(unchangedReady.count(), 3, TestTimeout::mediumMs());
    QCOMPARE(unchangedReady.last().at(1).value<QImage>(), QImage::fromData(parent));
    QCOMPARE(unchanged.requestCount, 1);
}

void QGCCachedTileSetTest::_testOnlyMissingTilesLeftToDownload_data()
{
    QTest::addColumn<bool>("sendsSavedTile");
    QTest::newRow("the server sends the tile the set has") << true;
    QTest::newRow("the server sends no tile at all") << false;
}

void QGCCachedTileSetTest::_testOnlyMissingTilesLeftToDownload()
{
    QFETCH(bool, sendsSavedTile);

    const QString type = QStringLiteral("CustomURL Custom");
    Fact* const url = SettingsManager::instance()->appSettings()->customURL();
    const auto restore = qScopeGuard([url, original = url->rawValue()]() { url->setRawValue(original); });
    url->setRawValue(QStringLiteral("https://%1.example/{z}/{x}/{y}").arg(sendsSavedTile ? QStringLiteral("working") : QStringLiteral("failing")));
    getQGCMapEngine()->ensureInitialized();
    const QByteArray image = UnitTestTileGenerator::syntheticImageTileData();
    QGCMapEngine::cacheTile(type, UrlFactory::long2tileX(type, 10.02, 13), UrlFactory::lat2tileY(type, 10.02, 13), 13, image, QStringLiteral("png"));

    const PendingTileSet tileSet(QStringLiteral("Viewed"), 2, type);
    QVERIFY(tileSet);
    QCOMPARE(tileSet->savedTileCount(), 1U);
    CannedNetworkAccessManager server;
    const CannedAnswer notFound{.error = QNetworkReply::ContentNotFoundError, .httpStatus = 404};
    server.answers = QList<CannedAnswer>(sendsSavedTile ? 1 : 2, notFound);
    server.body = image;
    tileSet->setNetworkManager(&server);

    if (sendsSavedTile) {
        tileSet->createDownloadTask();
        QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
        QCOMPARE(server.requestCount, 2);
        QCOMPARE(server.requests.last().path().section(u'/', 1, 1), QStringLiteral("13"));
        QCOMPARE(tileSet->errorCount(), 0U);
        QCOMPARE(tileSet->totalTileCount(), 1U);
        QVERIFY(tileSet->complete());
        return;
    }

    expectLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(QStringLiteral("has none of the tiles")));
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(server.requestCount, 2);
    QCOMPARE(tileSet->errorCount(), 1U);
    QCOMPARE(tileSet->totalTileCount(), 2U);
    QVERIFY(!tileSet->complete());

    // Nothing was given up for good: the tile is asked for again
    tileSet->resumeDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(tileSet->complete(), TestTimeout::mediumMs());
    QCOMPARE(tileSet->savedTileCount(), 2U);
}

void QGCCachedTileSetTest::_testDownloadEndsWithoutTileAddresses_data()
{
    QTest::addColumn<QString>("token");
    QTest::addColumn<int>("errorCount");

    QTest::newRow("no access token") << QString() << 0;
    QTest::newRow("outside the area of the map") << QStringLiteral("token") << kTilesPastTheFirstRequests;
}

void QGCCachedTileSetTest::_testDownloadEndsWithoutTileAddresses()
{
    QFETCH(QString, token);
    QFETCH(int, errorCount);

    Fact* const tokenSetting = SettingsManager::instance()->appSettings()->vworldToken();
    const auto restoreToken = qScopeGuard([tokenSetting, before = tokenSetting->rawValue()]() { tokenSetting->setRawValue(before); });
    tokenSetting->setRawValue(token);

    CannedNetworkAccessManager server;
    const PendingTileSet tileSet(QStringLiteral("No Address"), kTilesPastTheFirstRequests, QStringLiteral("VWorld Street Map"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    if (token.isEmpty()) {
        expectAppMessage(QRegularExpression(QStringLiteral("Map Not Downloaded.*No Address.*VWorld Street Map")));
    } else {
        expectLogMessage("MapTiles.QGCCachedTileSet", QtWarningMsg, QRegularExpression(QStringLiteral("has none of the tiles")));
    }
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(server.requestCount, 0);
    QCOMPARE(tileSet->errorCount(), static_cast<quint32>(errorCount));
    QVERIFY(!tileSet->complete());
}

void QGCCachedTileSetTest::_testDownloadStopsWhenTheConnectionIsLost()
{
    CannedNetworkAccessManager server;
    // As many as all attempts for all tiles would take
    server.answers = QList<CannedAnswer>(kTilesPastTheFirstRequests * 3, CannedAnswer{.error = QNetworkReply::HostNotFoundError});
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Offline"), kTilesPastTheFirstRequests);
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    expectAppMessage(QRegularExpression(QStringLiteral("Map Download Stopped.*Offline.*cannot reach")));
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!server.answers.isEmpty());
    QCOMPARE(tileSet->errorCount(), 0U);
    QVERIFY(!tileSet->complete());

    server.answers.clear();
    tileSet->resumeDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(kTilesPastTheFirstRequests));
    QVERIFY(tileSet->complete());
}

void QGCCachedTileSetTest::_testDownloadStopsWhenTilesCannotBeSaved_data()
{
    QTest::addColumn<bool>("persistenceDisabled");
    QTest::addColumn<bool>("beforeTheRequest");
    QTest::newRow("the cache cannot be written") << false << false;
    QTest::newRow("saving data is off") << true << true;
    QTest::newRow("saving data is turned off meanwhile") << true << false;
}

void QGCCachedTileSetTest::_testDownloadStopsWhenTilesCannotBeSaved()
{
    QFETCH(bool, persistenceDisabled);
    QFETCH(bool, beforeTheRequest);

    // A tile cache of its own, which another connection can make refuse tiles
    const QString cachePath = tempFilePath("cache.db");
    UnitTestTileGenerator::shutdownMapEngine();
    getQGCMapEngine()->init(cachePath);
    const auto restoreEngine = qScopeGuard([]() {
        UnitTestTileGenerator::shutdownMapEngine();
        UnitTestTileGenerator::initMapEngine();
    });
    Fact* const disablePersistence = SettingsManager::instance()->appSettings()->disableAllPersistence();
    const auto restorePersistence = qScopeGuard([disablePersistence]() { disablePersistence->setRawValue(false); });

    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Unsaved"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);
    const QGCSqlHelper::ScopedConnection cache(cachePath);
    QVERIFY(cache.isValid());
    QSqlQuery trigger(cache.database());
    if (!persistenceDisabled) {
        QVERIFY(trigger.exec(QStringLiteral("CREATE TRIGGER refuse BEFORE INSERT ON Tiles BEGIN SELECT RAISE(ABORT, 'refused'); END")));
        expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("refused")));
    }
    expectAppMessage(QRegularExpression(QStringLiteral("Unsaved.*could not be saved|Unsaved.*cannot be saved")));

    disablePersistence->setRawValue(persistenceDisabled && beforeTheRequest);
    tileSet->createDownloadTask();
    if (!beforeTheRequest) {
        QTRY_COMPARE_WITH_TIMEOUT(server.requestCount, 1, TestTimeout::mediumMs());
        disablePersistence->setRawValue(persistenceDisabled);
        server.replies.at(0)->finishNormally();
    }
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    if (!persistenceDisabled) {
        verifyExpectedLogMessage();
    }
    verifyExpectedLogMessage();
    QCOMPARE(server.requestCount, beforeTheRequest ? 0 : 1);
    QCOMPARE(tileSet->savedTileCount(), 0U);
    QVERIFY(!tileSet->complete());

    // The tile is still to be downloaded
    disablePersistence->setRawValue(false);
    QVERIFY(trigger.exec(QStringLiteral("DROP TRIGGER IF EXISTS refuse")));
    server.holdReplies = false;
    tileSet->resumeDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    QCOMPARE(tileSet->savedTileCount(), 1U);
    QVERIFY(tileSet->complete());
}

void QGCCachedTileSetTest::_testDownloadWaitsWhileTheServerWantsNoRequests_data()
{
    QTest::addColumn<bool>("cancelled");
    QTest::newRow("it goes on afterwards") << false;
    QTest::newRow("cancelled meanwhile") << true;
}

void QGCCachedTileSetTest::_testDownloadWaitsWhileTheServerWantsNoRequests()
{
    QFETCH(bool, cancelled);

    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    TileServerPauses::setInstanceForTest(&pauses);
    const auto restorePauses = qScopeGuard([]() { TileServerPauses::setInstanceForTest(nullptr); });

    CannedNetworkAccessManager server;
    server.answers = {CannedAnswer{.error = QNetworkReply::UnknownContentError, .httpStatus = 429, .retryAfter = QByteArrayLiteral("60")}};
    server.body = savedTileBody();
    const PendingTileSet tileSet(QStringLiteral("Paused"));
    QVERIFY(tileSet);
    tileSet->setNetworkManager(&server);

    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    tileSet->createDownloadTask();
    QTRY_VERIFY_WITH_TIMEOUT(pauses.paused(kPendingTileSetType), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(tileSet->downloading());
    QVERIFY(tileSet->waitingForServer());

    if (cancelled) {
        // At once: the pause can be minutes long
        tileSet->cancelDownloadTask();
        QVERIFY(!tileSet->downloading());
        QVERIFY(!tileSet->waitingForServer());
    }
    QVERIFY(scheduler.advanceBy(std::chrono::seconds{60}));
    QVERIFY(!tileSet->waitingForServer());
    QCOMPARE(server.requestCount, cancelled ? 1 : 2);
    QTRY_VERIFY_WITH_TIMEOUT(!tileSet->downloading(), TestTimeout::mediumMs());
    QCOMPARE(tileSet->savedTileCount(), cancelled ? 0U : 1U);
    QCOMPARE(tileSet->errorCount(), 0U);
}

UT_REGISTER_TEST(QGCCachedTileSetTest)
