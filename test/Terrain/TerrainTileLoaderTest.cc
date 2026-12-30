#include "TerrainTileLoaderTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSet>
#include <QtCore/QUrl>
#include <QtGui/QImage>

#include "Fixtures/CannedNetwork.h"
#include "ManualScheduler.h"
#include "QGCMapUrlEngine.h"
#include "ScriptedTerrainDataMonitor.h"
#include "TerrainTile.h"
#include "TerrainTileLoader.h"
#include "TileServerPauses.h"
#include "UnitTestTileGenerator.h"

void TerrainTileLoaderTest::_testCancelTakesAWaitingDownloadOffTheQueue()
{
    // Sea tiles no other test reads: one more than are downloaded at once
    const std::optional<TerrainSample> sample = TerrainSample::at(QGeoCoordinate(8.4, 50.1));
    QVERIFY(sample.has_value());
    QList<TerrainTileLoader::TileKey> keys;
    for (int i = 0; i <= TerrainTileLoader::kMaxConcurrentDownloads; i++) {
        keys.append({.x = sample->tile().x + i, .y = sample->tile().y, .zoom = TerrainTile::kZoom});
    }
    const TerrainTileLoader::TileKey waiting = keys.last();
    const QUrl waitingUrl = UrlFactory::getTileURL(QStringLiteral("QGC Terrain"), waiting.x, waiting.y, waiting.zoom);
    // At hand without the network
    const TerrainTile::Key flatTile = TerrainSample::at(UnitTestTerrainData::flat10Region.center())->tile();
    const TerrainTileLoader::TileKey atHand{.x = flatTile.x, .y = flatTile.y, .zoom = TerrainTile::kZoom};

    ScriptedTerrainDataMonitor monitor;
    monitor.succeedCheck();
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = UnitTestTileGenerator::syntheticTerrariumTileData(waiting.x, waiting.y, waiting.zoom);
    TerrainTileLoader loader(nullptr, &server, &monitor);
    QSet<TerrainTileLoader::TileKey> loaded;
    (void) connect(&loader, &TerrainTileLoader::tileLoaded, this, [&loaded](const TerrainTileLoader::TileKey& key, const QImage&) { (void) loaded.insert(key); });

    UnitTestTileGenerator::setForcedMissCount(keys.count());
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    for (const TerrainTileLoader::TileKey& key : std::as_const(keys)) {
        loader.load(key);
    }
    // The tile cache answers in turn: once it has served this tile, every tile before it has
    // missed, and has its download or its place in the queue
    loader.load(atHand);
    QTRY_VERIFY_WITH_TIMEOUT(loaded.contains(atHand), TestTimeout::mediumMs());
    QCOMPARE(server.replies.count(), TerrainTileLoader::kMaxConcurrentDownloads);
    QVERIFY(!server.requests.contains(waitingUrl));

    // A download ends, and the one that was cancelled does not start in its place
    loader.cancel(waiting);
    server.replies.first()->finishNormally();
    QCOMPARE(server.replies.count(), TerrainTileLoader::kMaxConcurrentDownloads);
    QVERIFY(!loaded.contains(waiting));

    // Asked for again, it is downloaded as if for the first time
    UnitTestTileGenerator::setForcedMissCount(1);
    loader.load(waiting);
    QTRY_VERIFY_WITH_TIMEOUT(server.requests.contains(waitingUrl), TestTimeout::mediumMs());
    server.replies.last()->finishNormally();
    QVERIFY(loaded.contains(waiting));
}

void TerrainTileLoaderTest::_testServerThatAskedToWaitIsNotAsked()
{
    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    TileServerPauses::setInstanceForTest(&pauses);
    const auto restorePauses = qScopeGuard([] { TileServerPauses::setInstanceForTest(nullptr); });

    ScriptedTerrainDataMonitor monitor;
    monitor.succeedCheck();
    CannedNetworkAccessManager server;
    server.answers = {CannedAnswer{.error = QNetworkReply::UnknownContentError, .httpStatus = 429, .retryAfter = QByteArrayLiteral("60")}};
    TerrainTileLoader loader(nullptr, &server, &monitor);
    QList<TerrainTileLoader::TileKey> failed;
    (void) connect(&loader, &TerrainTileLoader::tileFailed, this, [&failed](const TerrainTileLoader::TileKey& key, const QString&) { failed.append(key); });

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    const TerrainTileLoader::TileKey refused{.x = 5010, .y = 3010, .zoom = TerrainTile::kZoom};
    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    loader.load(refused);
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();

    // Fails at once, as whoever asked for terrain waits for the answer
    const TerrainTileLoader::TileKey next{.x = 5011, .y = 3010, .zoom = TerrainTile::kZoom};
    loader.load(next);
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(failed, (QList<TerrainTileLoader::TileKey>{refused, next}));
    QCOMPARE(server.requestCount, 1);
}

UT_REGISTER_TEST(TerrainTileLoaderTest)
