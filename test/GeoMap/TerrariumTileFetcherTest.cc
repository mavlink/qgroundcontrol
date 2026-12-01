#include "TerrariumTileFetcherTest.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <QtCore/QBuffer>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QImage>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "Fixtures/CannedNetwork.h"
#include "HeightField.h"
#include "QGCMapUrlEngine.h"
#include "QGeoFileTileCacheQGC.h"
#include "TerrainTileLoader.h"
#include "TerrariumTileFetcher.h"
#include "TileMath.h"
#include "UnitTestTileGenerator.h"

// These tests run the production terrarium pipeline: tile cache misses are served
// synthetic terrarium PNGs built from the UnitTestTerrainData regions (see
// UnitTestTileGenerator). No network access ever occurs. Network-fallback tests
// force generator misses and serve canned replies from a mock QNetworkAccessManager.

namespace {
constexpr int kGridSize = 16;
constexpr int kExpectedCount = (kGridSize + 1) * (kGridSize + 1);
constexpr int kFineZoom = 13;  ///< patch span ~3.2km at this latitude, inside the 11km test regions

TileMath::TileKey keyOver(const QGeoCoordinate& coord, int zoom)
{
    return TileMath::tileForWorld(TileMath::geoToWorld(coord), zoom);
}

using CannedReply = CannedNetworkReply;
using MockNam = CannedNetworkAccessManager;
}  // namespace

void TerrariumTileFetcherTest::_deliversFlatRegionHeights()
{
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    const int requestId = source.requestPatchHeights(keyOver(flat10Region().center(), kFineZoom), kGridSize);
    QCOMPARE_GT(requestId, 0);
    QVERIFY(readySpy.isEmpty());  // delivery is async, never re-entrant

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), requestId);
    QVERIFY(failedSpy.isEmpty());

    // 10m encodes exactly in terrarium's 1/256 m quanta, so bilinear sampling
    // of a flat field must return it exactly
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    for (float h : heights) {
        QCOMPARE(h, static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation));
    }
}

void TerrariumTileFetcherTest::_deliversSlopeRegionHeights()
{
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    source.requestPatchHeights(keyOver(linearSlopeRegion().center(), kFineZoom), kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());

    // The slope rises 100m/km west to east: each row must rise substantially
    // across the ~3.2km ground span of a zoom-13 patch at this latitude
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    const int verticesPerEdge = kGridSize + 1;
    for (int row = 0; row < verticesPerEdge; row++) {
        const float west = heights.at(row * verticesPerEdge);
        const float east = heights.at((row * verticesPerEdge) + kGridSize);
        QCOMPARE_GT(east - west, 50.0f);
        // Bilinear sampling keeps adjacent vertices smooth on a linear slope:
        // vertices are ~200m apart, a rise of ~30m
        for (int col = 0; col < kGridSize; col++) {
            const float a = heights.at((row * verticesPerEdge) + col);
            const float b = heights.at((row * verticesPerEdge) + col + 1);
            QCOMPARE_LT(qAbs(b - a), 40.0f);
        }
    }
}

void TerrariumTileFetcherTest::_patchSamplingMatchesFieldSampling()
{
    // Cross-source vertex identity: heights sampled from the tile image (patch
    // delivery) and from the decoded field grid must be bit-identical, or
    // patches meshed from different sources crack at shared edges
    HeightField field;
    TerrariumTileFetcher source;
    source.setHeightField(&field);
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    const TileMath::TileKey key = keyOver(linearSlopeRegion().center(), kFineZoom);
    const int requestId = source.requestPatchHeights(key, kGridSize);
    QVERIFY(source.requestTile(key));

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    // Inserted only after its anchors
    QTRY_VERIFY_WITH_TIMEOUT(field.hasTile(key), TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), requestId);

    // South row and east column resolve canonically into the neighbors' cells
    // (the anchor there) and the interior absorbs that mismatch, so only the
    // boundary vertices owned by this tile (north row, west column) must match
    const auto imageHeights = readySpy.first().at(1).value<QList<float>>();
    const QList<float> fieldHeights = field.samplePatch(key, kGridSize);
    QCOMPARE(imageHeights.count(), kExpectedCount);
    QCOMPARE(fieldHeights.count(), kExpectedCount);
    for (int i = 0; i < kGridSize; i++) {
        const int northIndex = i;
        const int westIndex = i * (kGridSize + 1);
        QCOMPARE(fieldHeights.at(northIndex), imageHeights.at(northIndex));
        QCOMPARE(fieldHeights.at(westIndex), imageHeights.at(westIndex));
    }
}

void TerrariumTileFetcherTest::_coarseZoomDeliversRealTerrain()
{
    // Terrarium serves one tile per patch at any zoom, so coarse patches get real
    // terrain — no flat floor or blend band (the old TerrainHeightSource fetch-storm hack)
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    constexpr int coarseZoom = 11;  // below the old TerrainHeightSource's minimum terrain zoom
    source.requestPatchHeights(keyOver(flat10Region().center(), coarseZoom), kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QVERIFY(failedSpy.isEmpty());

    // The ~13km patch overlaps the test regions (flat 10m, plus the adjacent
    // slope region): real unscaled terrain must show at least the flat region's
    // height (flat zeros or a blend-band scale would deliver 0 everywhere)
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    float maxHeight = std::numeric_limits<float>::lowest();
    for (float h : heights) {
        maxHeight = qMax(maxHeight, h);
    }
    QCOMPARE_GE(maxHeight, static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation));
}

void TerrariumTileFetcherTest::_deepZoomSamplesAncestorTile()
{
    // The dataset tops out at z15: deeper patches must fetch the z15 ancestor and
    // sample its sub-window instead of requesting tiles that don't exist
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    constexpr int deepZoom = 18;
    const TileMath::TileKey key = keyOver(flat10Region().center(), deepZoom);
    source.requestPatchHeights(key, kGridSize);

    const TileMath::TileKey fetched = source.lastFetchKey();
    QCOMPARE(fetched.zoom, TerrariumTileFetcher::kMaxTileZoom);
    QCOMPARE(fetched.x, key.x >> (deepZoom - TerrariumTileFetcher::kMaxTileZoom));
    QCOMPARE(fetched.y, key.y >> (deepZoom - TerrariumTileFetcher::kMaxTileZoom));

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    for (float h : heights) {
        QCOMPARE(h, static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation));
    }
}

void TerrariumTileFetcherTest::_cancelPreventsDelivery()
{
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    const TileMath::TileKey key = keyOver(flat10Region().center(), kFineZoom);
    const int requestId = source.requestPatchHeights(key, kGridSize);
    source.cancelRequest(requestId);

    // The same tile's next request is delivered together with every waiter on that tile, cancelled one included
    const int barrierId = source.requestPatchHeights(key, kGridSize);
    QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(readySpy.count(), 1);
    QCOMPARE(readySpy.first().at(0).toInt(), barrierId);
    QVERIFY(failedSpy.isEmpty());
}

void TerrariumTileFetcherTest::_invalidGridSizeFails()
{
    TerrariumTileFetcher source;
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^requestPatchHeights rejected:")));
    const int requestId = source.requestPatchHeights(keyOver(flat10Region().center(), kFineZoom), 0);
    verifyExpectedLogMessage();
    QCOMPARE_GT(requestId, 0);
    QVERIFY(failedSpy.isEmpty());  // failure is async too

    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QVERIFY(readySpy.isEmpty());
}

void TerrariumTileFetcherTest::_oversizeGridSizeFails()
{
    // A gridSize beyond the supported maximum is a programming error: warn and
    // fail async like the other invalid inputs
    MockNam nam;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("gridSize")));
    const int requestId =
        source.requestPatchHeights(keyOver(flat10Region().center(), kFineZoom), TerrariumTileFetcher::kMaxGridSize + 1);
    verifyExpectedLogMessage();
    QCOMPARE_GT(requestId, 0);

    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QVERIFY(readySpy.isEmpty());
    QCOMPARE(nam.requestCount, 0);
}

void TerrariumTileFetcherTest::_invalidKeyFails()
{
    // An invalid key must fail asynchronously before any shift arithmetic or
    // fetch machinery runs
    MockNam nam;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^requestPatchHeights rejected:")));
    const int requestId = source.requestPatchHeights(TileMath::TileKey{0, 0, -1}, kGridSize);
    verifyExpectedLogMessage();
    QCOMPARE_GT(requestId, 0);

    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QVERIFY(readySpy.isEmpty());
    QCOMPARE(nam.requestCount, 0);
}

void TerrariumTileFetcherTest::_networkFallbackDeliversAndCaches()
{
    // Write-back puts this tile in the shared per-process cache DB. Other tests
    // read the same tile, and get from the DB the body the generator would serve.
    const TileMath::TileKey key = keyOver(flat10Region().center(), kFineZoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    // Two forced generator misses: the first request must fall back to the
    // network; the second must be served by the write-back cached tile (the
    // DB hit precedes the generator, so the second miss stays unconsumed)
    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);
    QCOMPARE(nam.lastUrl, UrlFactory::getTileURL(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey), key.x,
                                                 key.y, key.zoom));
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    for (float h : heights) {
        QCOMPARE(h, static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation));
    }

    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);  // cached by write-back: no second network fetch
}

void TerrariumTileFetcherTest::_networkFetchWaitsForTheDataVersionCheck_data()
{
    QTest::addColumn<bool>("checkSucceeds");
    QTest::addColumn<int>("zoom");

    // A tile each: one that was stored would answer the other row's request
    QTest::newRow("the check succeeds") << true << 3;
    QTest::newRow("the check fails") << false << 11;
}

void TerrariumTileFetcherTest::_networkFetchWaitsForTheDataVersionCheck()
{
    QFETCH(bool, checkSucceeds);
    QFETCH(int, zoom);

    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    // QGC has just started: the published data version is still being asked for
    ScriptedTerrainDataMonitor monitor;
    TerrariumTileFetcher source(nullptr, &nam, &monitor);
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Two requests for the tile share the one wait
    source.requestPatchHeights(key, kGridSize);
    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(monitor.fetchCount, 1, TestTimeout::mediumMs());

    // Fetched now, the tile would be stored as one of the version the cache has recorded, which
    // the check may be about to find replaced
    QCOMPARE(nam.requestCount, 0);
    QVERIFY(readySpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());

    if (checkSucceeds) {
        monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
        QCOMPARE(nam.requestCount, 1);
        QVERIFY(failedSpy.isEmpty());
    } else {
        expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg,
                         QRegularExpression(QStringLiteral("data version could not be checked")));
        monitor.answerHeldCheck(std::nullopt);
        QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 2, TestTimeout::mediumMs());
        QCOMPARE(nam.requestCount, 0);
        QVERIFY(readySpy.isEmpty());
        verifyExpectedLogMessage();
    }
}

void TerrariumTileFetcherTest::_networkErrorFails()
{
    constexpr int zoom = 12;

    MockNam nam;  // empty body: canned network error
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Fetch failures must be visible without logging configuration (matches
    // the map tile / Copernicus convention); repeats are throttled
    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));

    const int requestId = source.requestPatchHeights(keyOver(flat10Region().center(), zoom), kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QCOMPARE(nam.requestCount, 1);
    QVERIFY(readySpy.isEmpty());
    verifyExpectedLogMessage();
}

void TerrariumTileFetcherTest::_networkGarbageBodyFailsAndNotCached()
{
    // An HTTP-200 non-PNG body (e.g. an error page) must fail the request and
    // must NOT be written back to the cache
    const TileMath::TileKey centerKey = keyOver(flat10Region().center(), kFineZoom);
    // Off other tests' keys: the valid retry is written back to the shared per-process cache DB.
    // This tile lies outside the flat region, which is fine here: no heights are checked.
    const TileMath::TileKey key{centerKey.x, centerKey.y + 2, kFineZoom};

    MockNam nam;
    nam.body = QByteArrayLiteral("this is not a png");
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    ignoreLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));
    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);

    // Garbage was not cached: the retry misses again and re-fetches, this time
    // getting a valid tile
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 2);
}

void TerrariumTileFetcherTest::_networkWrongSizeImageFailsAndNotCached()
{
    // A decodable body that isn't a 256x256 tile (e.g. a CDN placeholder image)
    // is not elevation data: it must fail delivery, and caching it would poison
    // the shared cache — every retry would hit the same invalid tile
    constexpr int zoom = 8;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    QImage placeholder(100, 100, QImage::Format_RGB32);
    placeholder.fill(Qt::black);
    QBuffer buffer(&nam.body);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(placeholder.save(&buffer, "PNG"));

    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    ignoreLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));
    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);

    // The wrong-size image was not cached: the retry misses again and
    // re-fetches, this time getting a valid tile
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 2);
}

void TerrariumTileFetcherTest::_cachedUnusableTileFallsBackToNetwork()
{
    // Pre-seed the shared cache with an undecodable body: the cache-hit path
    // must treat it as a miss and recover via the network — failing would
    // wedge the tile on the same bytes every retry until cache eviction
    const TileMath::TileKey centerKey = keyOver(flat10Region().center(), kFineZoom);
    // Off other tests' keys: the seeded garbage stays in the shared per-process cache DB.
    // The tile north of the center one is the only other one wholly inside the flat region.
    const TileMath::TileKey key{centerKey.x, centerKey.y - 1, kFineZoom};
    // The cache worker runs tasks in order: the store lands before the lookup
    QGeoFileTileCacheQGC::cacheTile(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey), key.x, key.y,
                                    key.zoom, QByteArrayLiteral("garbage"), QStringLiteral("png"));

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);  // cache hit rejected, recovered from the network
    QVERIFY(failedSpy.isEmpty());
    const auto heights = readySpy.first().at(1).value<QList<float>>();
    QCOMPARE(heights.count(), kExpectedCount);
    for (float h : heights) {
        QCOMPARE(h, static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation));
    }
}

void TerrariumTileFetcherTest::_duplicateRequestsShareOneFetch()
{
    constexpr int zoom = 10;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Same tile requested twice before either completes: one shared fetch
    // must serve both (only one forced miss gets consumed)
    const int requestId1 = source.requestPatchHeights(key, kGridSize);
    const int requestId2 = source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);

    QList<int> readyIds{readySpy.at(0).at(0).toInt(), readySpy.at(1).at(0).toInt()};
    std::sort(readyIds.begin(), readyIds.end());
    const QList<int> expectedIds{qMin(requestId1, requestId2), qMax(requestId1, requestId2)};
    QCOMPARE(readyIds, expectedIds);
}

void TerrariumTileFetcherTest::_cancelOneWaiterKeepsSharedFetchAlive()
{
    constexpr int zoom = 9;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    const int requestId1 = source.requestPatchHeights(key, kGridSize);
    const int requestId2 = source.requestPatchHeights(key, kGridSize);
    source.cancelRequest(requestId1);

    // Cancelling one waiter must not abort the shared fetch for the other
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), requestId2);
    QVERIFY(failedSpy.isEmpty());
}

void TerrariumTileFetcherTest::_cancelDestroysAbortedReply()
{
    // Cleanup must not rely on abort emitting finished (real QNetworkReply does,
    // but it isn't guaranteed here — CannedReply::abort is a no-op)
    constexpr int zoom = 1;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    nam.holdReplies = true;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    const int requestId = source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, 1, TestTimeout::mediumMs());

    const QPointer<CannedReply> reply(nam.replies.at(0));
    source.cancelRequest(requestId);
    QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), TestTimeout::mediumMs());
}

void TerrariumTileFetcherTest::_cancelledFetchDoesNotReachTheNetwork_data()
{
    QTest::addColumn<QString>("state");
    QTest::addColumn<double>("longitude");

    // Where the load of the tile is when its only request is cancelled. A tile each: the one
    // fetched at the end is written back to the shared per-process cache DB.
    QTest::newRow("looked up in the cache") << QStringLiteral("lookup") << 50.1;
    QTest::newRow("waiting for the data version check") << QStringLiteral("versionCheck") << 70.1;
}

void TerrariumTileFetcherTest::_cancelledFetchDoesNotReachTheNetwork()
{
    QFETCH(QString, state);
    QFETCH(double, longitude);
    const bool versionCheck = (state == QStringLiteral("versionCheck"));

    // Sea tiles no other test reads: the synthetic tile of one is that of all of them
    const TileMath::TileKey key = keyOver(QGeoCoordinate(5.123, longitude), kFineZoom);
    const QUrl url =
        UrlFactory::getTileURL(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey), key.x, key.y, key.zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    ScriptedTerrainDataMonitor monitor;
    if (!versionCheck) {
        monitor.succeedCheck();
    }
    TerrariumTileFetcher source(nullptr, &nam, &monitor);
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);
    const auto answered = [](const QSignalSpy& spy, int requestId) {
        for (const QList<QVariant>& arguments : spy) {
            if (arguments.at(0).toInt() == requestId) {
                return true;
            }
        }
        return false;
    };
    // The tile cache answers in turn: once it has served this tile, which is at hand without the
    // network, it has answered for every tile asked for before
    const auto tileCacheAnswered = [&source, &readySpy, &answered]() {
        const int barrierId = source.requestPatchHeights(keyOver(flat10Region().center(), 6), kGridSize);
        return QTest::qWaitFor([&readySpy, &answered, barrierId]() { return answered(readySpy, barrierId); },
                               TestTimeout::mediumMs());
    };

    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    UnitTestTileGenerator::setForcedMissCount(1);
    const int cancelledId = source.requestPatchHeights(key, kGridSize);
    if (versionCheck) {
        QTRY_COMPARE_WITH_TIMEOUT(monitor.fetchCount, 1, TestTimeout::mediumMs());
    }

    source.cancelRequest(cancelledId);

    // What the load was waiting for comes about, and the tile is still not fetched: on a map
    // that is panned, tiles nobody waits for would hold up those wanted now
    if (versionCheck) {
        monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    }
    QVERIFY(tileCacheAnswered());
    QVERIFY(!nam.requests.contains(url));
    QVERIFY(!answered(readySpy, cancelledId));
    QVERIFY(!answered(failedSpy, cancelledId));

    // Asked for again, it is fetched as if for the first time
    UnitTestTileGenerator::setForcedMissCount(1);
    const int requestId = source.requestPatchHeights(key, kGridSize);
    QTRY_VERIFY_WITH_TIMEOUT(nam.requests.contains(url), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(answered(readySpy, requestId), TestTimeout::mediumMs());
    QCOMPARE(nam.requests.count(url), 1);
}

void TerrariumTileFetcherTest::_downloadsDoNotWaitTheirTurn()
{
    // More sea tiles no other test reads than a loader with a limit downloads at once
    constexpr int tileCount = TerrainTileLoader::kMaxConcurrentDownloads + 2;
    const TileMath::TileKey first = keyOver(QGeoCoordinate(5.123, 80.1), kFineZoom);

    MockNam nam;
    nam.holdReplies = true;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());

    UnitTestTileGenerator::setForcedMissCount(tileCount);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    for (int i = 0; i < tileCount; i++) {
        source.requestPatchHeights(TileMath::TileKey{first.x + i, first.y, first.zoom}, kGridSize);
    }

    // None of the downloads ends, and all of them start: the map gives up no tile it has asked
    // for, so behind a limit the tiles in view would wait for those of everywhere it has been
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, tileCount, TestTimeout::mediumMs());
}

void TerrariumTileFetcherTest::_staleCancelledReplyDoesNotFailNewRequest()
{
    // A cancelled reply whose finished emission lands late must not touch the
    // state of a newer fetch for the same tile installed in the meantime
    constexpr int zoom = 7;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    nam.holdReplies = true;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);
    QSignalSpy failedSpy(&source, &HeightSource::patchHeightsFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    const int requestId1 = source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, 1, TestTimeout::mediumMs());
    source.cancelRequest(requestId1);

    // Real QNetworkReply::abort() emits finished synchronously inside
    // cancelRequest; deliver it now, while the reply is still alive
    // (cancelRequest schedules deleteLater on it). The stale guard must
    // ignore it and a new fetch for the same tile must deliver normally
    nam.replies.at(0)->finishAsAborted();

    const int requestId2 = source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, 2, TestTimeout::mediumMs());
    nam.replies.at(1)->finishNormally();

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), requestId2);
    QVERIFY(failedSpy.isEmpty());
}

void TerrariumTileFetcherTest::_tileRequestPopulatesField()
{
    HeightField field;
    TerrariumTileFetcher source;
    source.setHeightField(&field);

    const TileMath::TileKey key = keyOver(flat10Region().center(), kFineZoom);
    QVERIFY(source.requestTile(key));
    QCOMPARE(field.tileCount(), 0);  // delivery is async, never re-entrant

    // Inserted only after its anchors
    QTRY_VERIFY_WITH_TIMEOUT(field.hasTile(key), TestTimeout::mediumMs());
    QCOMPARE_GE(field.tileCount(), 2);

    // 10m encodes exactly in terrarium quanta; bilinear blend of equal corners
    // may differ by rounding only
    const double height = field.heightAt(TileMath::geoToWorld(flat10Region().center()));
    QCOMPARE_LT(qAbs(height - UnitTestTerrainData::Flat10Region::amslElevation), 0.01);
}

void TerrariumTileFetcherTest::_deepZoomTileRequestFetchesAncestor()
{
    // The dataset tops out at z15: a deeper tile request must fetch and store
    // the z15 ancestor (the pyramid sub-windows it at sample time)
    HeightField field;
    TerrariumTileFetcher source;
    source.setHeightField(&field);

    constexpr int deepZoom = 18;
    const TileMath::TileKey key = keyOver(flat10Region().center(), deepZoom);
    QVERIFY(source.requestTile(key));

    const TileMath::TileKey fetched = source.lastFetchKey();
    QCOMPARE(fetched.zoom, TerrariumTileFetcher::kMaxTileZoom);
    QCOMPARE(fetched.x, key.x >> (deepZoom - TerrariumTileFetcher::kMaxTileZoom));
    QCOMPARE(fetched.y, key.y >> (deepZoom - TerrariumTileFetcher::kMaxTileZoom));

    // Inserted only after its anchors
    QTRY_VERIFY_WITH_TIMEOUT(field.hasTile(fetched), TestTimeout::mediumMs());
    QCOMPARE_GE(field.tileCount(), 2);

    const double height = field.heightAt(TileMath::geoToWorld(flat10Region().center()));
    QCOMPARE_LT(qAbs(height - UnitTestTerrainData::Flat10Region::amslElevation), 0.01);
}

void TerrariumTileFetcherTest::_duplicateTileRequestsShareOneFetch()
{
    constexpr int zoom = 6;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);
    QSignalSpy regionSpy(&field, &HeightField::regionChanged);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Same tile requested twice before the fetch completes: one shared fetch,
    // one insert
    QVERIFY(source.requestTile(key));
    QVERIFY(source.requestTile(key));
    QTRY_COMPARE_WITH_TIMEOUT(regionSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);
    QCOMPARE(field.tileCount(), 1);
}

void TerrariumTileFetcherTest::_heldTileNotRefetched()
{
    constexpr int zoom = 5;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);
    QSignalSpy regionSpy(&field, &HeightField::regionChanged);

    UnitTestTileGenerator::setForcedMissCount(3);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    QVERIFY(source.requestTile(key));
    QTRY_COMPARE_WITH_TIMEOUT(regionSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);

    // The field already holds this tile: a new request is a satisfied no-op
    QVERIFY(source.requestTile(key));
    // Negative window: a refetch would come from the local tile cache well within 250 ms
    QVERIFY_NO_SIGNAL_WAIT(regionSpy, 250);
    QCOMPARE(nam.requestCount, 1);
}

void TerrariumTileFetcherTest::_tileFetchFailureLeavesFieldIntact()
{
    constexpr int zoom = 4;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;  // empty body: canned network error
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);
    QSignalSpy regionSpy(&field, &HeightField::regionChanged);
    QSignalSpy replyFinishedSpy(&nam, &QNetworkAccessManager::finished);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    ignoreLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));
    QVERIFY(source.requestTile(key));
    // The fetcher handles the failed reply within the same finished emission
    QTRY_COMPARE_WITH_TIMEOUT(replyFinishedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);
    QVERIFY(regionSpy.isEmpty());
    QCOMPARE(field.tileCount(), 0);

    // Failure clears the in-flight key: a retry fetches again and succeeds
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    QVERIFY(source.requestTile(key));
    QTRY_COMPARE_WITH_TIMEOUT(regionSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 2);
    QCOMPARE(field.tileCount(), 1);
}

void TerrariumTileFetcherTest::_fieldRequestKeepsFetchAliveAfterCancel()
{
    constexpr int zoom = 2;
    const TileMath::TileKey key = keyOver(flat10Region().center(), zoom);

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    nam.holdReplies = true;
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);
    QSignalSpy regionSpy(&field, &HeightField::regionChanged);
    QSignalSpy readySpy(&source, &HeightSource::patchHeightsReady);

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    const int requestId = source.requestPatchHeights(key, kGridSize);
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, 1, TestTimeout::mediumMs());

    // The field piggybacks on the patch fetch already in flight
    QVERIFY(source.requestTile(key));
    QCOMPARE(nam.requestCount, 1);

    // Cancelling the last patch waiter must not abort a fetch the field wants
    source.cancelRequest(requestId);
    nam.replies.at(0)->finishNormally();

    QTRY_COMPARE_WITH_TIMEOUT(regionSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(field.tileCount(), 1);
    QVERIFY(readySpy.isEmpty());  // the cancelled patch request stays silent
}

void TerrariumTileFetcherTest::_tileRequestGuards()
{
    MockNam nam;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());

    // No field attached: rejected before any fetch machinery runs
    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^requestTile rejected:")));
    QVERIFY(!source.requestTile(keyOver(flat10Region().center(), 3)));
    verifyExpectedLogMessage();

    HeightField field;
    source.setHeightField(&field);
    expectLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^requestTile rejected:")));
    QVERIFY(!source.requestTile(TileMath::TileKey{0, 0, -1}));
    verifyExpectedLogMessage();

    QCOMPARE(nam.requestCount, 0);
    QCOMPARE(field.tileCount(), 0);
}

void TerrariumTileFetcherTest::_fineTileHeldUntilAnchorsArrive_data()
{
    QTest::addColumn<double>("longitudeOffset");
    QTest::addColumn<int>("fineX");
    QTest::addColumn<int>("fineY");
    QTest::addColumn<int>("anchorCount");

    // Longitude offsets keep each row's anchors apart and off the test regions:
    // no other test writes tiles back to the shared cache there
    QTest::newRow("inside its anchor") << 1.0 << 4 << 4 << 1;
    QTest::newRow("on its anchor's west edge") << 2.0 << 0 << 4 << 2;
    QTest::newRow("in its anchor's NW corner") << 3.0 << 0 << 0 << 4;
}

void TerrariumTileFetcherTest::_fineTileHeldUntilAnchorsArrive()
{
    QFETCH(double, longitudeOffset);
    QFETCH(int, fineX);
    QFETCH(int, fineY);
    QFETCH(int, anchorCount);

    const QGeoCoordinate coord(flat10Region().center().latitude(),
                               flat10Region().center().longitude() + longitudeOffset);
    const TileMath::TileKey anchor = keyOver(coord, TerrariumTileFetcher::kAnchorZoom);
    const int shift = kFineZoom - TerrariumTileFetcher::kAnchorZoom;
    const TileMath::TileKey key{(anchor.x << shift) + fineX, (anchor.y << shift) + fineY, kFineZoom};

    MockNam nam;
    nam.body = UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, key.zoom);
    nam.holdReplies = true;
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);
    QSignalSpy regionSpy(&field, &HeightField::regionChanged);

    UnitTestTileGenerator::setForcedMissCount(anchorCount + 1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // A fine tile request also fetches the anchor of every tile it touches:
    // its own, plus the neighbors' across an anchor boundary
    QVERIFY(source.requestTile(key));
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, anchorCount + 1, TestTimeout::mediumMs());
    const QString finePath = QStringLiteral("/%1/%2/%3.png").arg(key.zoom).arg(key.x).arg(key.y);
    CannedReply* fineReply = nullptr;
    QList<CannedReply*> anchorReplies;
    for (CannedReply* const reply : std::as_const(nam.replies)) {
        if (reply->request().url().path().endsWith(finePath)) {
            fineReply = reply;
        } else {
            anchorReplies.append(reply);
        }
    }
    QVERIFY(fineReply);
    QCOMPARE(anchorReplies.count(), anchorCount);

    // Fine tile first: inserting it now would leave neighbors without any data
    // rendering 0 m next to real terrain
    fineReply->finishNormally();  // the fetcher handles the reply synchronously
    QVERIFY(regionSpy.isEmpty());
    QCOMPARE(field.tileCount(), 0);

    for (int i = 0; i < (anchorCount - 1); i++) {
        anchorReplies.at(i)->finishNormally();
        QTRY_COMPARE_WITH_TIMEOUT(field.tileCount(), i + 1, TestTimeout::mediumMs());
        QVERIFY(!field.hasTile(key));
    }
    anchorReplies.last()->finishNormally();
    QTRY_VERIFY_WITH_TIMEOUT(field.hasTile(key), TestTimeout::mediumMs());
    QCOMPARE(field.tileCount(), anchorCount + 1);
    QVERIFY(field.hasTile(anchor));
    QCOMPARE(regionSpy.count(), anchorCount + 1);
    QCOMPARE(regionSpy.last()[0].toRectF().width(), TileMath::tileSpanAtZoom(kFineZoom));
}

void TerrariumTileFetcherTest::_edgePatchKeepsItsHeightsWhereNoDataLiesBeyond_data()
{
    QTest::addColumn<double>("longitudeOffset");
    QTest::addColumn<int>("fineX");
    QTest::addColumn<int>("fineY");

    // Longitude offsets as in _fineTileHeldUntilAnchorsArrive. A patch asks the cell east or
    // south of an edge vertex before its own, so the SE corner is the one that could take
    // heights from where there are none.
    QTest::newRow("in its anchor's NW corner") << 5.0 << 0 << 0;
    QTest::newRow("in its anchor's SE corner") << 6.0 << 7 << 7;
}

void TerrariumTileFetcherTest::_edgePatchKeepsItsHeightsWhereNoDataLiesBeyond()
{
    QFETCH(double, longitudeOffset);
    QFETCH(int, fineX);
    QFETCH(int, fineY);

    const QGeoCoordinate coord(flat10Region().center().latitude(),
                               flat10Region().center().longitude() + longitudeOffset);
    const TileMath::TileKey anchor = keyOver(coord, TerrariumTileFetcher::kAnchorZoom);
    const int shift = kFineZoom - TerrariumTileFetcher::kAnchorZoom;
    const TileMath::TileKey key{(anchor.x << shift) + fineX, (anchor.y << shift) + fineY, kFineZoom};

    // The tiles of an offline tile set with no connection: the corner tile of the area and its
    // own anchor can be had, the three anchors beyond the corner cannot. Both hold 10 m ground.
    const TileMath::TileKey flatKey = keyOver(flat10Region().center(), kFineZoom);
    const QByteArray flatTile = UnitTestTileGenerator::syntheticTerrariumTileData(flatKey.x, flatKey.y, flatKey.zoom);
    const QStringList reachable = {
        QStringLiteral("/%1/%2/%3.png").arg(key.zoom).arg(key.x).arg(key.y),
        QStringLiteral("/%1/%2/%3.png").arg(anchor.zoom).arg(anchor.x).arg(anchor.y),
    };
    MockNam nam;
    nam.bodyForUrl = [&](const QUrl& url) {
        const bool inSet = std::any_of(reachable.cbegin(), reachable.cend(),
                                       [&url](const QString& path) { return url.path().endsWith(path); });
        return inSet ? flatTile : QByteArray();
    };
    HeightField field;
    TerrariumTileFetcher source(nullptr, &nam, _checkedDataMonitor());
    source.setHeightField(&field);

    constexpr int kFetchCount = 5;  // the tile, its anchor and the three anchors beyond the corner
    UnitTestTileGenerator::setForcedMissCount(kFetchCount);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    ignoreLogMessage("GeoMap.TerrariumTileFetcher", QtWarningMsg, QRegularExpression(QStringLiteral("failed")));
    QVERIFY(source.requestTile(key));
    QTRY_VERIFY_WITH_TIMEOUT(field.hasTile(key), TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, kFetchCount);
    QVERIFY(field.hasTile(anchor));
    QCOMPARE(field.tileCount(), 2);

    // An edge that took the height of the ground beyond it, where the field has none, would
    // draw the rim of the area sloping down to 0 m
    const QList<float> heights = field.samplePatch(key, kGridSize);
    QCOMPARE(heights.count(), kExpectedCount);
    for (int i = 0; i < heights.count(); i++) {
        QVERIFY2(heights.at(i) == static_cast<float>(UnitTestTerrainData::Flat10Region::amslElevation),
                 qPrintable(QStringLiteral("vertex %1 is at %2 m").arg(i).arg(heights.at(i))));
    }
}

UT_REGISTER_TEST(TerrariumTileFetcherTest, TestLabel::Integration, TestLabel::Terrain)
