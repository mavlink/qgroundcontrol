#include "QGCCachedTileSetTest.h"

#include <algorithm>

#include <QtCore/QBuffer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QImage>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "PropertyTestHelper.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTile.h"
#include "TerrainDataMonitor.h"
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

void QGCCachedTileSetTest::_testTileOfAReplacedDataVersionIsNotSaved_data()
{
    QTest::addColumn<bool>("requestedBeforeTheChange");
    QTest::addColumn<double>("longitude");

    QTest::newRow("requested before the data version changed") << true << 20.02;
    QTest::newRow("requested since") << false << 21.02;
}

void QGCCachedTileSetTest::_testTileOfAReplacedDataVersionIsNotSaved()
{
    QFETCH(bool, requestedBeforeTheChange);
    QFETCH(double, longitude);

    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);
    QGCMapEngine* const engine = getQGCMapEngine();
    engine->ensureInitialized();

    // An offline terrain set of a small area, not downloaded yet
    QGCCachedTileSet* const tileSet =
        new QGCCachedTileSet(QStringLiteral("Replaced Data ") + QString::number(longitude));
    tileSet->setMapTypeStr(terrain);
    tileSet->setType(terrain);
    tileSet->setTopleftLat(10.021);
    tileSet->setTopleftLon(longitude);
    tileSet->setBottomRightLat(10.02);
    tileSet->setBottomRightLon(longitude + 0.001);
    tileSet->setMinZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setMaxZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setTotalTileCount(1);
    // Receives the cache's answers: destroyed with this scope, so that a late one finds no handler
    QObject receiver;
    bool saved = false;
    QGCCreateTileSetTask* const createTask = new QGCCreateTileSetTask(tileSet);
    (void) connect(createTask, &QGCCreateTileSetTask::tileSetSaved, &receiver, [&saved]() { saved = true; });
    QVERIFY(engine->addTask(createTask));
    QTRY_VERIFY_WITH_TIMEOUT(saved, TestTimeout::mediumMs());
    const auto cleanup = qScopeGuard([engine, tileSet]() {
        (void) engine->addTask(new QGCDeleteTileSetTask(tileSet->id()));
        delete tileSet;
    });

    // What the set still has to download. Asking marks the tiles as downloading, as a download does.
    const auto tilesToDownload = [engine, tileSet]() {
        QList<QGCTile> tiles;
        bool fetched = false;
        QObject listReceiver;
        QGCGetTileDownloadListTask* const task = new QGCGetTileDownloadListTask(tileSet->id(), 16);
        (void) connect(task, &QGCGetTileDownloadListTask::tileListFetched, &listReceiver,
                       [&tiles, &fetched](const QQueue<QGCTile*>& queue) {
                           for (const QGCTile* const tile : queue) {
                               tiles.append(*tile);
                           }
                           qDeleteAll(queue);
                           fetched = true;
                       });
        if (!engine->addTask(task)) {
            return tiles;
        }
        (void) UnitTest::waitForCondition([&fetched]() { return fetched; }, TestTimeout::mediumMs(),
                                          QStringLiteral("tile download list fetched"));
        return tiles;
    };

    const QList<QGCTile> requested = tilesToDownload();
    QVERIFY(!requested.isEmpty());
    const QGCTile tile = requested.constFirst();
    const QByteArray image = UnitTestTileGenerator::syntheticTerrariumTileData(tile.x, tile.y, tile.z);

    // Saved behind the deletion of the old version's tiles, a tile fetched before it would be
    // kept as one of the new version, with nothing left to replace it
    const int currentGeneration = TerrainDataMonitor::instance()->dataGeneration();
    tileSet->tileDownloaded(tile.hash, image, requestedBeforeTheChange ? currentGeneration - 1 : currentGeneration);

    QCOMPARE(tileSet->savedTileCount(), static_cast<quint32>(requestedBeforeTheChange ? 0 : 1));
    // It is downloaded again in place of being saved
    const QList<QGCTile> remaining = tilesToDownload();
    const bool queuedAgain = std::any_of(remaining.cbegin(), remaining.cend(),
                                         [&tile](const QGCTile& other) { return other.hash == tile.hash; });
    QCOMPARE(queuedAgain, requestedBeforeTheChange);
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
    tileSet.tileDownloaded(UrlFactory::getTileHash(terrain, 1, 1, QGCTerrainElevationProvider::kMaxZoom), body,
                           TerrainDataMonitor::instance()->dataGeneration());
    verifyExpectedLogMessage();

    QCOMPARE(tileSet.errorCount(), static_cast<quint32>(1));
    QCOMPARE(tileSet.savedTileCount(), static_cast<quint32>(0));
}

UT_REGISTER_TEST(QGCCachedTileSetTest, TestLabel::Unit)
