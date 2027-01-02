#include "TerrainElevationTest.h"

#include <functional>

#include <QtCore/QObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QtMath>
#include <QtTest/QSignalSpy>

#include "Fixtures/CannedNetwork.h"
#include "Geodesy.h"
#include "QGCMapEngine.h"
#include "QGCMapUrlEngine.h"
#include "ScriptedTerrainDataMonitor.h"
#include "TerrainElevation.h"
#include "UnitTestTileGenerator.h"

// These tests run the production terrain pipeline: a tile cache miss is served a synthetic
// terrarium tile built from the UnitTestTerrainData regions (see UnitTestTileGenerator), so the
// network is never used. The tests of the network path force generator misses and answer from a
// scripted network access manager.

namespace {

/// A service whose version check and network are scripted. Declared in this order, the service
/// is destroyed before what it uses.
struct ScriptedTerrain
{
    ScriptedTerrainDataMonitor monitor;
    CannedNetworkAccessManager server;
    TerrainElevation terrain{nullptr, &server, &monitor};
};

QUrl tileUrl(const TerrainTile::Key& key)
{
    return UrlFactory::getTileURL(QStringLiteral("QGC Terrain"), key.x, key.y, TerrainTile::kZoom);
}

QByteArray syntheticTile(const TerrainTile::Key& key)
{
    return UnitTestTileGenerator::syntheticTerrariumTileData(key.x, key.y, TerrainTile::kZoom);
}

/// The longitude @a px pixels east of the west edge of a tile
double longitudeAt(const TerrainTile::Key& tile, double px)
{
    const double worldPixels = static_cast<double>(TerrainTile::kTilesPerSide) * TerrainTile::kSizePixels;
    return ((((tile.x * TerrainTile::kSizePixels) + px) / worldPixels) * 360.0) - 180.0;
}

/// A coordinate well inside the flat region whose tile and the tiles around it lie in the region
QGeoCoordinate flatCoordinate()
{
    return UnitTestTerrainData::flat10Region.center();
}

}  // namespace

void TerrainElevationTest::_testHeights()
{
    TerrainElevation terrain;

    // In the order asked for, whatever tiles they are in
    const QList<QGeoCoordinate> coordinates = {flatCoordinate(), QGeoCoordinate(0.005, 0.005), linearSlopeRegion().center()};
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = terrain.requestHeights(coordinates, this, [&answer](const TerrainHeights& result) { answer = result; });

    // Never answered from within the call, even when nothing has to be loaded
    QVERIFY(!answer.has_value());
    QVERIFY(request.isActive());

    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(!request.isActive());
    QVERIFY(answer->ok());
    QCOMPARE(answer->heights.count(), coordinates.count());
    QCOMPARE(answer->heights[0], UnitTestTerrainData::Flat10Region::amslElevation);
    QCOMPARE(answer->heights[1], 0.0);
    // Halfway up the slope from -100 m to 1000 m. Its pixels hold whole meters.
    QVERIFY2(qAbs(answer->heights[2] - 450.0) <= 1.0, qPrintable(QString::number(answer->heights[2])));

    // The tiles are decoded by now
    answer.reset();
    const TerrainRequest again = terrain.requestHeights({flatCoordinate()}, this, [&answer](const TerrainHeights& result) { answer = result; });
    QVERIFY(!answer.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QCOMPARE(answer->heights, QList<double>{UnitTestTerrainData::Flat10Region::amslElevation});
}

void TerrainElevationTest::_testHeightsIfLoaded()
{
    TerrainElevation terrain;
    const QList<QGeoCoordinate> coordinates = {flatCoordinate(), hillRegion().center()};

    // Nothing yet, but asking starts the load
    QVERIFY(!terrain.heightsIfLoaded(coordinates).has_value());

    std::optional<TerrainHeights> heights;
    QTRY_VERIFY_WITH_TIMEOUT((heights = terrain.heightsIfLoaded(coordinates)).has_value(), TestTimeout::mediumMs());
    QVERIFY(heights->ok());
    QCOMPARE(heights->heights.count(), 2);
    QCOMPARE(heights->heights[0], UnitTestTerrainData::Flat10Region::amslElevation);
    // The top of the hill, to within what a pixel beside the peak loses
    QVERIFY2(qAbs(heights->heights[1] - UnitTestTerrainData::HillRegion::radiusMts) < 1.0, qPrintable(QString::number(heights->heights[1])));
}

void TerrainElevationTest::_testOutsideCoverage()
{
    TerrainElevation terrain;
    const QList<QGeoCoordinate> coordinates = {flatCoordinate(), QGeoCoordinate(86.0, 10.0)};

    const std::optional<TerrainHeights> loaded = terrain.heightsIfLoaded(coordinates);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->status, TerrainStatus::OutsideCoverage);

    std::optional<TerrainHeights> answer;
    const TerrainRequest request = terrain.requestHeights(coordinates, this, [&answer](const TerrainHeights& result) { answer = result; });
    QVERIFY(!answer.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::shortMs());
    QCOMPARE(answer->status, TerrainStatus::OutsideCoverage);
    QVERIFY(answer->heights.isEmpty());
}

void TerrainElevationTest::_testPathHeights()
{
    TerrainElevation terrain;

    // Two segments of different lengths within the flat region
    const QGeoCoordinate center = flatCoordinate();
    const QList<QGeoCoordinate> path = {QGeoCoordinate(center.latitude(), center.longitude() - 0.02), QGeoCoordinate(center.latitude(), center.longitude() + 0.02),
                                        QGeoCoordinate(center.latitude() + 0.005, center.longitude() + 0.02)};
    std::optional<TerrainPathHeights> answer;
    const TerrainRequest request = terrain.requestPathHeights(path, this, [&answer](const TerrainPathHeights& result) { answer = result; });
    QVERIFY(!answer.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->segments.count(), path.count() - 1);

    for (qsizetype i = 0; i < answer->segments.count(); i++) {
        const TerrainPathHeights::Segment& segment = answer->segments[i];
        const double length = Geodesy::geodesicDistance(path[i], path[i + 1]);

        // A height at each end, and as few in between as keep them within the spacing
        QCOMPARE(segment.heights.count(), qCeil(length / TerrainElevation::kPathSpacingMeters) + 1);
        QVERIFY(segment.distanceBetween <= TerrainElevation::kPathSpacingMeters);
        QVERIFY2(qAbs((segment.distanceBetween * (segment.heights.count() - 1)) - length) < (length * 0.005),
                 qPrintable(QStringLiteral("%1 heights %2 m apart over %3 m").arg(segment.heights.count()).arg(segment.distanceBetween).arg(length)));
        for (const double height : segment.heights) {
            QCOMPARE(height, UnitTestTerrainData::Flat10Region::amslElevation);
        }
    }
}

void TerrainElevationTest::_testPathNeedsTwoCoordinates()
{
    TerrainElevation terrain;

    std::optional<TerrainPathHeights> answer;
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("at least two")));
    const TerrainRequest request = terrain.requestPathHeights({flatCoordinate()}, this, [&answer](const TerrainPathHeights& result) { answer = result; });
    verifyExpectedLogMessage();

    QVERIFY(!answer.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::shortMs());
    QCOMPARE(answer->status, TerrainStatus::Unavailable);
    QVERIFY(answer->segments.isEmpty());
}

void TerrainElevationTest::_testTiles()
{
    TerrainElevation terrain;
    // A request holds its tiles until it is answered, also when they are more than are kept
    terrain.setMaxTilesKept(1);

    const std::optional<TerrainSample> hill = TerrainSample::at(hillRegion().center());
    QVERIFY(hill.has_value());
    const TerrainTile::Key flat = TerrainSample::at(flatCoordinate())->tile();
    const TerrainTile::Key sea = TerrainSample::at(QGeoCoordinate(0.005, 0.005))->tile();
    std::optional<TerrainTiles> answer;
    const TerrainRequest request = terrain.requestTiles({flat, sea, hill->tile()}, this, [&answer](const TerrainTiles& result) { answer = result; });
    QVERIFY(!answer.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->tiles.count(), 3);
    QCOMPARE(answer->tiles.value(flat).heightAt(128, 128), UnitTestTerrainData::Flat10Region::amslElevation);
    QCOMPARE(answer->tiles.value(sea).heightAt(128, 128), 0.0);
    const double peak = hill->height([&answer](const TerrainTile::Key& key) {
        const auto it = answer->tiles.constFind(key);
        return (it == answer->tiles.constEnd()) ? nullptr : &it.value();
    });
    QVERIFY2(qAbs(peak - UnitTestTerrainData::HillRegion::radiusMts) < 1.0, qPrintable(QString::number(peak)));

    // Nothing asked for is nothing missing
    answer.reset();
    const TerrainRequest none = terrain.requestTiles({}, this, [&answer](const TerrainTiles& result) { answer = result; });
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::shortMs());
    QVERIFY(answer->ok());
    QVERIFY(answer->tiles.isEmpty());
}

void TerrainElevationTest::_testTileOutOfReachIsLeftOutUntilItLoads()
{
    // One tile is at hand, and the download of the other fails. No other test reads that one: it is fetched at the end.
    const TerrainTile::Key atHand = TerrainSample::at(flatCoordinate())->tile();
    const TerrainTile::Key outOfReach = TerrainSample::at(QGeoCoordinate(14.321, 45.678))->tile();
    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    scripted.server.holdReplies = true;
    scripted.terrain.setFailedTileBackoffMs(0);
    const QSignalSpy missingTileLoaded(&scripted.terrain, &TerrainElevation::missingTileLoaded);
    QTRY_VERIFY_WITH_TIMEOUT(scripted.terrain.heightsIfLoaded({flatCoordinate()}).has_value(), TestTimeout::mediumMs());

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainTiles> answer;
    const auto requestBoth = [&]() {
        answer.reset();
        return scripted.terrain.requestTiles({atHand, outOfReach}, this, [&answer](const TerrainTiles& result) { answer = result; });
    };
    TerrainRequest request = requestBoth();
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.replies.count(), 1, TestTimeout::mediumMs());
    QVERIFY(!answer.has_value());

    // The connection is back for the next try, which starts as the request is answered without the tile
    scripted.server.body = syntheticTile(outOfReach);
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("canned error")));
    scripted.server.replies[0]->finishNormally();
    verifyExpectedLogMessage();
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QCOMPARE(answer->status, TerrainStatus::Unavailable);
    QCOMPARE(answer->tiles.keys(), QList<TerrainTile::Key>{atHand});
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.replies.count(), 2, TestTimeout::mediumMs());

    // Only the tile that was missing is announced, and then it is there
    QCOMPARE(missingTileLoaded.count(), 0);
    scripted.server.replies[1]->finishNormally();
    QCOMPARE(missingTileLoaded.count(), 1);
    request = requestBoth();
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->tiles.count(), 2);
    QCOMPARE(missingTileLoaded.count(), 1);
}

void TerrainElevationTest::_testTileLeftOutForTheVersionCheckIsAnnounced()
{
    // No connection: the first check of the data version fails, and the next one gets no answer yet
    ScriptedTerrain scripted;
    scripted.monitor.fetches = {std::nullopt};
    const auto tileAt = [this, &scripted](const TerrainTile::Key& key) {
        std::optional<TerrainTiles> answer;
        const TerrainRequest request = scripted.terrain.requestTiles({key}, this, [&answer](const TerrainTiles& result) { answer = result; });
        (void) QTest::qWaitFor([&answer]() { return answer.has_value(); }, TestTimeout::mediumMs());
        return answer;
    };
    const QSignalSpy missingTileLoaded(&scripted.terrain, &TerrainElevation::missingTileLoaded);
    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("version could not be checked")));
    QVERIFY(tileAt(TerrainSample::at(QGeoCoordinate(15.321, 46.678))->tile()).has_value());
    verifyExpectedLogMessage();

    // With one check failed nothing waits for the next. No other test reads this tile: it is fetched at the end.
    const TerrainTile::Key key = TerrainSample::at(QGeoCoordinate(16.321, 47.678))->tile();
    scripted.server.body = syntheticTile(key);
    UnitTestTileGenerator::setForcedMissCount(1);
    const std::optional<TerrainTiles> without = tileAt(key);
    QVERIFY(without.has_value());
    QVERIFY(without->tiles.isEmpty());

    // The connection is back
    scripted.monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    QTRY_COMPARE_WITH_TIMEOUT(missingTileLoaded.count(), 1, TestTimeout::mediumMs());
    const std::optional<TerrainTiles> with = tileAt(key);
    QVERIFY(with.has_value());
    QVERIFY(with->ok());
}

void TerrainElevationTest::_testCancelledAndOrphanedRequestsAreNotAnswered()
{
    TerrainElevation terrain;
    const QList<QGeoCoordinate> coordinates = {flatCoordinate()};
    QStringList answered;
    const auto record = [&answered](const QString& name) { return [&answered, name](const TerrainHeights&) { answered.append(name); }; };

    TerrainRequest cancelled = terrain.requestHeights(coordinates, this, record(QStringLiteral("cancelled")));
    cancelled.cancel();
    QVERIFY(!cancelled.isActive());

    // As a caller does that asks again before the first answer came
    TerrainRequest replaced = terrain.requestHeights(coordinates, this, record(QStringLiteral("replaced")));
    replaced = terrain.requestHeights(coordinates, this, record(QStringLiteral("replacement")));

    {
        const TerrainRequest dropped = terrain.requestHeights(coordinates, this, record(QStringLiteral("dropped")));
    }

    QObject* const context = new QObject(this);
    const TerrainRequest orphaned = terrain.requestHeights(coordinates, context, record(QStringLiteral("orphaned")));
    delete context;

    // Requests are answered in the order they were made
    const TerrainRequest last = terrain.requestHeights(coordinates, this, record(QStringLiteral("last")));
    QTRY_VERIFY_WITH_TIMEOUT(answered.contains(QStringLiteral("last")), TestTimeout::mediumMs());
    QCOMPARE(answered, (QStringList{QStringLiteral("replacement"), QStringLiteral("last")}));
}

void TerrainElevationTest::_testCallbackMayRequestAgain()
{
    TerrainElevation terrain;
    TerrainRequest request;
    int answers = 0;

    // A caller that asks again from its callback, replacing the request being answered
    std::function<void(const TerrainHeights&)> askAgain = [&](const TerrainHeights& result) {
        QVERIFY(result.ok());
        if (++answers < 3) {
            request = terrain.requestHeights({flatCoordinate()}, this, askAgain);
        }
    };
    request = terrain.requestHeights({flatCoordinate()}, this, askAgain);

    QTRY_COMPARE_WITH_TIMEOUT(answers, 3, TestTimeout::mediumMs());
    QVERIFY(!request.isActive());
}

void TerrainElevationTest::_testTileFromNetworkWaitsForTheVersionCheck()
{
    // A tile no other test reads: once fetched it is in the tile cache, where a forced miss of
    // the generator no longer makes it one
    const QGeoCoordinate coordinate(12.345, 67.891);
    const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
    QVERIFY(sample.has_value());
    QVERIFY(sample->neighborTiles().isEmpty());
    const TerrainTile::Key tile = sample->tile();

    ScriptedTerrain scripted;
    scripted.server.bodyForUrl = [tile](const QUrl&) { return syntheticTile(tile); };

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = scripted.terrain.requestHeights({coordinate}, this, [&answer](const TerrainHeights& result) { answer = result; });

    // The tile is not cached, and the check it started has not been answered: the cache would
    // take a tile fetched now for one of the version it has recorded
    QTRY_COMPARE_WITH_TIMEOUT(scripted.monitor.fetchCount, 1, TestTimeout::mediumMs());
    QVERIFY(scripted.server.requests.isEmpty());
    QVERIFY(!answer.has_value());

    scripted.monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());

    QCOMPARE(scripted.server.requests, QList<QUrl>{tileUrl(tile)});
    QVERIFY(answer->ok());
    QCOMPARE(answer->heights, QList<double>{0.0});

    // The tile was stored: a service that has not decoded it reads it without the network
    ScriptedTerrain later;
    UnitTestTileGenerator::setForcedMissCount(1);
    QTRY_VERIFY_WITH_TIMEOUT(later.terrain.heightsIfLoaded({coordinate}).has_value(), TestTimeout::mediumMs());
    QVERIFY(later.server.requests.isEmpty());
    QCOMPARE(later.monitor.fetchCount, 0);
}

void TerrainElevationTest::_testUndecodableCachedTileIsFetchedAgain()
{
    // A tile no other test reads
    const QGeoCoordinate coordinate(23.456, 78.912);
    const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
    QVERIFY(sample.has_value());
    QVERIFY(sample->neighborTiles().isEmpty());
    const TerrainTile::Key tile = sample->tile();

    // The cache worker runs its tasks in order: this is stored before the tile is looked up
    QGCMapEngine::cacheTile(QStringLiteral("QGC Terrain"), tile.x, tile.y, TerrainTile::kZoom, QByteArrayLiteral("not a tile"), QStringLiteral("png"));

    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    scripted.server.bodyForUrl = [tile](const QUrl&) { return syntheticTile(tile); };

    // Failing would read the same body on every try: the tile is fetched as if it were not cached
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = scripted.terrain.requestHeights({coordinate}, this, [&answer](const TerrainHeights& result) { answer = result; });
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->heights, QList<double>{0.0});
    QCOMPARE(scripted.server.requests, QList<QUrl>{tileUrl(tile)});

    // The fetched tile replaced the bad entry (the tile cache saves an upsert): a service that
    // has not decoded it reads it from the cache, with no network
    ScriptedTerrain later;
    std::optional<TerrainHeights> again;
    QTRY_VERIFY_WITH_TIMEOUT((again = later.terrain.heightsIfLoaded({coordinate})).has_value(), TestTimeout::mediumMs());
    QVERIFY(again->ok());
    QVERIFY(later.server.requests.isEmpty());
    QCOMPARE(scripted.server.requests.count(), 1);
}

void TerrainElevationTest::_testTileOutOfReach_data()
{
    QTest::addColumn<bool>("versionChecked");
    QTest::addColumn<QByteArray>("networkBody");
    QTest::addColumn<int>("networkRequests");
    QTest::addColumn<QString>("warning");

    // No connection: the check fails, and nothing else is asked of the network
    QTest::newRow("version not checked") << false << QByteArray() << 0 << QStringLiteral("version could not be checked");
    QTest::newRow("network error") << true << QByteArray() << 1 << QStringLiteral("canned error");
    // Such as the sign-in page of a captive portal
    QTest::newRow("not a tile") << true << QByteArray("<html>Sign in to continue</html>") << 1 << QStringLiteral("not a terrain tile");
}

void TerrainElevationTest::_testTileOutOfReach()
{
    QFETCH(bool, versionChecked);
    QFETCH(QByteArray, networkBody);
    QFETCH(int, networkRequests);
    QFETCH(QString, warning);

    ScriptedTerrain scripted;
    scripted.server.bodyForUrl = [networkBody](const QUrl&) { return networkBody; };
    if (versionChecked) {
        scripted.monitor.succeedCheck();
    } else {
        scripted.monitor.fetches = {std::nullopt};
    }

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainHeights> answer;
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(warning));
    const TerrainRequest request = scripted.terrain.requestHeights({flatCoordinate()}, this, [&answer](const TerrainHeights& result) { answer = result; });
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();

    QCOMPARE(answer->status, TerrainStatus::Unavailable);
    QVERIFY(answer->heights.isEmpty());
    QCOMPARE(scripted.server.requests.count(), networkRequests);

    // The tile is not asked for again at once, as a vehicle that polls would have it
    const std::optional<TerrainHeights> polled = scripted.terrain.heightsIfLoaded({flatCoordinate()});
    QVERIFY(polled.has_value());
    QCOMPARE(polled->status, TerrainStatus::Unavailable);
    QCOMPARE(scripted.server.requests.count(), networkRequests);
}

void TerrainElevationTest::_testTileDoesNotWaitForACheckAfterOneFailed()
{
    // A tile no other test reads: it is fetched at the end
    const QGeoCoordinate coordinate(34.567, 89.123);
    const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
    QVERIFY(sample.has_value());
    QVERIFY(sample->neighborTiles().isEmpty());
    const TerrainTile::Key tile = sample->tile();

    // No connection: the first check of the data version fails, and those after it get no answer
    ScriptedTerrain scripted;
    scripted.monitor.fetches = {std::nullopt};
    scripted.server.bodyForUrl = [tile](const QUrl&) { return syntheticTile(tile); };

    const auto heightsAt = [this, &scripted](const QGeoCoordinate& at) {
        std::optional<TerrainHeights> answer;
        const TerrainRequest request = scripted.terrain.requestHeights({at}, this, [&answer](const TerrainHeights& result) { answer = result; });
        (void) QTest::qWaitFor([&answer]() { return answer.has_value(); }, TestTimeout::mediumMs());
        return answer;
    };

    // Whether a tile can be fetched is not known until the check is answered: the request waits this once
    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("version could not be checked")));
    const std::optional<TerrainHeights> first = heightsAt(flatCoordinate());
    verifyExpectedLogMessage();
    QVERIFY(first.has_value());
    QCOMPARE(first->status, TerrainStatus::Unavailable);
    QCOMPARE(scripted.monitor.fetchCount, 1);

    // The next check is made, but with the last one failed nothing waits for its answer
    UnitTestTileGenerator::setForcedMissCount(1);
    const std::optional<TerrainHeights> second = heightsAt(coordinate);
    QVERIFY2(second.has_value(), "the request waited for a check of the data version that was not answered");
    QCOMPARE(second->status, TerrainStatus::Unavailable);
    QCOMPARE(scripted.monitor.fetchCount, 2);
    QVERIFY(scripted.server.requests.isEmpty());

    const std::optional<TerrainHeights> polled = scripted.terrain.heightsIfLoaded({coordinate});
    QVERIFY(polled.has_value());
    QCOMPARE(polled->status, TerrainStatus::Unavailable);
    QCOMPARE(scripted.monitor.fetchCount, 2);

    // The connection is back: the tile is fetched after all
    scripted.monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.requests, QList<QUrl>{tileUrl(tile)}, TestTimeout::mediumMs());
    const std::optional<TerrainHeights> third = heightsAt(coordinate);
    QVERIFY(third.has_value());
    QVERIFY(third->ok());
    QCOMPARE(third->heights, QList<double>{0.0});
}

void TerrainElevationTest::_testNeighborOutOfReachIsDoneWithout()
{
    // On the slope, a quarter of a pixel inside the east edge of a tile: its height is between
    // the last pixel of that tile and the first of the next
    const TerrainTile::Key tile = TerrainSample::at(linearSlopeRegion().center())->tile();
    const QGeoCoordinate coordinate(linearSlopeRegion().center().latitude(), longitudeAt(tile, TerrainTile::kSizePixels - 0.25));
    const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
    QVERIFY(sample.has_value());
    QCOMPARE(sample->tile(), tile);
    QCOMPARE(sample->neighborTiles().count(), 1);

    TerrainElevation withNeighbor;
    std::optional<TerrainHeights> continuous;
    const TerrainRequest continuousRequest = withNeighbor.requestHeights({coordinate}, this, [&continuous](const TerrainHeights& result) { continuous = result; });
    QTRY_VERIFY_WITH_TIMEOUT(continuous.has_value(), TestTimeout::mediumMs());
    QVERIFY(continuous->ok());

    // Only the coordinate's own tile can be had: as at the edge of an offline tile set with no
    // connection. Nothing is fetched, so this leaves the tile cache as it found it.
    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    const QGeoCoordinate middle(coordinate.latitude(), longitudeAt(tile, 128.5));
    QVERIFY(TerrainSample::at(middle)->neighborTiles().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(scripted.terrain.heightsIfLoaded({middle}).has_value(), TestTimeout::mediumMs());

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainHeights> clamped;
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("canned error")));
    const TerrainRequest clampedRequest = scripted.terrain.requestHeights({coordinate}, this, [&clamped](const TerrainHeights& result) { clamped = result; });
    QTRY_VERIFY_WITH_TIMEOUT(clamped.has_value(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(scripted.server.requests, QList<QUrl>{tileUrl(sample->neighborTiles().first())});

    // The request is answered all the same, from the tile's own last pixels
    QVERIFY(clamped->ok());
    const std::optional<TerrainTile> ownTile = TerrainTile::fromPng(syntheticTile(tile));
    QVERIFY(ownTile.has_value());
    const double ownHeight = sample->height([&ownTile, tile](const TerrainTile::Key& key) { return (key == tile) ? &*ownTile : nullptr; });
    QCOMPARE(clamped->heights.first(), ownHeight);
    // The slope rises eastward, so the neighbor's first pixel is higher
    QVERIFY2(continuous->heights.first() > clamped->heights.first(),
             qPrintable(QStringLiteral("%1 with the neighbor, %2 without").arg(continuous->heights.first()).arg(clamped->heights.first())));
}

void TerrainElevationTest::_testNeighborThatFailedIsNotWaitedForAgain()
{
    // On the slope, a quarter of a pixel inside the east edge of a tile
    const TerrainTile::Key tile = TerrainSample::at(linearSlopeRegion().center())->tile();
    const double latitude = linearSlopeRegion().center().latitude();
    const QGeoCoordinate coordinate(latitude, longitudeAt(tile, TerrainTile::kSizePixels - 0.25));
    QCOMPARE(TerrainSample::at(coordinate)->neighborTiles().count(), 1);

    // A failed tile is out of its backoff at once: as one is when downloads that time out one
    // after another have the last of them fail long after the first
    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    scripted.server.holdReplies = true;
    scripted.terrain.setFailedTileBackoffMs(0);

    const QGeoCoordinate middle(latitude, longitudeAt(tile, 128.5));
    QTRY_VERIFY_WITH_TIMEOUT(scripted.terrain.heightsIfLoaded({middle}).has_value(), TestTimeout::mediumMs());

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = scripted.terrain.requestHeights({coordinate}, this, [&answer](const TerrainHeights& result) { answer = result; });
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.replies.count(), 1, TestTimeout::mediumMs());
    QVERIFY(!answer.has_value());

    // The download of the neighbor fails. It is tried again, and the request is answered
    // without it while that download is still open.
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("canned error")));
    scripted.server.replies[0]->finishNormally();
    verifyExpectedLogMessage();
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.replies.count(), 2, TestTimeout::mediumMs());

    // So is a caller that polls
    const std::optional<TerrainHeights> polled = scripted.terrain.heightsIfLoaded({coordinate});
    QVERIFY(polled.has_value());
    QVERIFY(polled->ok());
}

void TerrainElevationTest::_testNeighborDoesNotWaitForACheckAfterOneFailed()
{
    // On the slope: a point in the middle of a tile, and one a quarter of a pixel inside each of
    // its east and west edges, whose heights reach into the tiles beside it
    const TerrainTile::Key tile = TerrainSample::at(linearSlopeRegion().center())->tile();
    const double latitude = linearSlopeRegion().center().latitude();
    const QGeoCoordinate middle(latitude, longitudeAt(tile, 128.5));
    const QGeoCoordinate nearEastEdge(latitude, longitudeAt(tile, TerrainTile::kSizePixels - 0.25));
    const QGeoCoordinate nearWestEdge(latitude, longitudeAt(tile, 0.25));
    const std::optional<TerrainSample> westSample = TerrainSample::at(nearWestEdge);
    QVERIFY(westSample.has_value());
    QCOMPARE(westSample->tile(), tile);
    QCOMPARE(westSample->neighborTiles().count(), 1);
    const TerrainTile::Key westTile = westSample->neighborTiles().first();
    QVERIFY(TerrainSample::at(middle)->neighborTiles().isEmpty());

    // No connection: the first check of the data version fails, and those after it get no answer
    ScriptedTerrain scripted;
    scripted.monitor.fetches = {std::nullopt};
    scripted.server.bodyForUrl = [westTile](const QUrl& url) { return (url == tileUrl(westTile)) ? syntheticTile(westTile) : QByteArray(); };

    // The tile itself is at hand, as one of an offline tile set is
    QTRY_VERIFY_WITH_TIMEOUT(scripted.terrain.heightsIfLoaded({middle}).has_value(), TestTimeout::mediumMs());

    const auto heightAt = [this, &scripted](const QGeoCoordinate& coordinate) {
        std::optional<TerrainHeights> answer;
        const TerrainRequest request = scripted.terrain.requestHeights({coordinate}, this, [&answer](const TerrainHeights& result) { answer = result; });
        (void) QTest::qWaitFor([&answer]() { return answer.has_value(); }, TestTimeout::mediumMs());
        return answer;
    };

    // The neighboring tile is not cached, and whether it can be fetched is not known until the
    // check is answered: the request waits for it this once
    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    expectLogMessage("Terrain.TerrainElevation", QtWarningMsg, QRegularExpression(QStringLiteral("version could not be checked")));
    const std::optional<TerrainHeights> first = heightAt(nearEastEdge);
    verifyExpectedLogMessage();
    QVERIFY(first.has_value());
    QVERIFY(first->ok());
    QCOMPARE(scripted.monitor.fetchCount, 1);

    // The next check is made, but with the last one failed nothing waits for its answer
    UnitTestTileGenerator::setForcedMissCount(1);
    const std::optional<TerrainHeights> second = heightAt(nearWestEdge);
    QVERIFY2(second.has_value(), "the request waited for a check of the data version that was not answered");
    QVERIFY(second->ok());
    QCOMPARE(scripted.monitor.fetchCount, 2);
    QVERIFY(scripted.server.requests.isEmpty());

    // The connection is back: the neighbor is fetched after all, and the height is read across the edge
    scripted.monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.requests, QList<QUrl>{tileUrl(westTile)}, TestTimeout::mediumMs());
    const std::optional<TerrainHeights> third = heightAt(nearWestEdge);
    QVERIFY(third.has_value());
    QVERIFY(third->ok());
    // The slope rises eastward, so the neighbor's last pixel is lower than the tile's first
    QVERIFY2(
        third->heights.first() < second->heights.first(), qPrintable(QStringLiteral("%1 with the neighbor, %2 without").arg(third->heights.first()).arg(second->heights.first())));
}

void TerrainElevationTest::_testDownloadsAreLimited()
{
    // Eight tiles no other test reads, none of them at hand
    QList<QGeoCoordinate> coordinates;
    for (int i = 0; i < 8; i++) {
        const QGeoCoordinate coordinate(5.123, 20.123 + (0.3 * i));
        const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
        QVERIFY(sample.has_value());
        QVERIFY(sample->neighborTiles().isEmpty());
        coordinates.append(coordinate);
    }

    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    scripted.server.holdReplies = true;
    scripted.server.body = syntheticTile(TerrainSample::at(coordinates.first())->tile());  // sea level, as all eight are

    UnitTestTileGenerator::setForcedMissCount(coordinates.count());
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    QVERIFY(!scripted.terrain.heightsIfLoaded(coordinates).has_value());

    // The tile cache answers in turn: once it has answered for this tile, asked for last, the
    // eight misses before it have each led to a download or to a place in the queue
    TerrainElevation probe;
    QTRY_VERIFY_WITH_TIMEOUT(probe.heightsIfLoaded({flatCoordinate()}).has_value(), TestTimeout::mediumMs());
    QCOMPARE(scripted.server.replies.count(), 6);

    // Each download that ends lets one that waited start
    scripted.server.replies[0]->finishNormally();
    QCOMPARE(scripted.server.replies.count(), 7);
    for (qsizetype i = 1; i < scripted.server.replies.count(); i++) {
        scripted.server.replies[i]->finishNormally();
    }
    QCOMPARE(scripted.server.replies.count(), coordinates.count());

    std::optional<TerrainHeights> heights;
    QTRY_VERIFY_WITH_TIMEOUT((heights = scripted.terrain.heightsIfLoaded(coordinates)).has_value(), TestTimeout::mediumMs());
    QVERIFY(heights->ok());
    QCOMPARE(heights->heights, QList<double>(coordinates.count(), 0.0));
}

void TerrainElevationTest::_testDataVersionChangeDropsDecodedTiles()
{
    ScriptedTerrain scripted;

    QTRY_VERIFY_WITH_TIMEOUT(scripted.terrain.heightsIfLoaded({flatCoordinate()}).has_value(), TestTimeout::mediumMs());

    // The cache deleted the tiles these heights were decoded from: an error in them was corrected
    emit scripted.monitor.dataVersionChanged(QStringLiteral("1.0.1"));
    QVERIFY(!scripted.terrain.heightsIfLoaded({flatCoordinate()}).has_value());
}

void TerrainElevationTest::_testDecodedTilesAreBounded()
{
    // Two tiles no other test reads, in different tiles, each needing only its own
    const QGeoCoordinate first(6.2, 30.1);
    const QGeoCoordinate second(6.2, 31.1);
    const std::optional<TerrainSample> firstSample = TerrainSample::at(first);
    const std::optional<TerrainSample> secondSample = TerrainSample::at(second);
    QVERIFY(firstSample.has_value() && secondSample.has_value());
    QVERIFY(firstSample->neighborTiles().isEmpty());
    QVERIFY(secondSample->neighborTiles().isEmpty());
    QVERIFY(!(firstSample->tile() == secondSample->tile()));

    TerrainElevation terrain;
    terrain.setMaxTilesKept(1);

    QTRY_VERIFY_WITH_TIMEOUT(terrain.heightsIfLoaded({first}).has_value(), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(terrain.heightsIfLoaded({second}).has_value(), TestTimeout::mediumMs());

    // Loading the second tile dropped the first, the least recently used
    QVERIFY(!terrain.heightsIfLoaded({first}).has_value());

    // A request that needs more tiles at once than are kept holds all of them until it is answered
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = terrain.requestHeights({first, second}, this, [&answer](const TerrainHeights& result) { answer = result; });
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->heights.count(), 2);

    // Answered, the request holds them no longer: one of the two was dropped
    QVERIFY(!terrain.heightsIfLoaded({first}).has_value() || !terrain.heightsIfLoaded({second}).has_value());
}

void TerrainElevationTest::_testPendingRequestDoesNotCostAPollItsTile()
{
    // Four sea tiles no other test reads, each needing only its own
    QList<QGeoCoordinate> coordinates;
    for (int i = 0; i < 4; i++) {
        const QGeoCoordinate coordinate(7.3, 40.1 + i);
        const std::optional<TerrainSample> sample = TerrainSample::at(coordinate);
        QVERIFY(sample.has_value());
        QVERIFY(sample->neighborTiles().isEmpty());
        coordinates.append(coordinate);
    }
    const QGeoCoordinate polled = coordinates.takeLast();

    ScriptedTerrain scripted;
    scripted.monitor.succeedCheck();
    scripted.server.holdReplies = true;
    scripted.server.body = syntheticTile(TerrainSample::at(polled)->tile());  // sea level, as all four are
    scripted.terrain.setMaxTilesKept(1);

    // A request that holds more tiles than are kept while it waits for the download of another:
    // as a long plan does
    UnitTestTileGenerator::setForcedMissCount(1);
    const auto forcedMisses = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    std::optional<TerrainHeights> answer;
    const TerrainRequest request = scripted.terrain.requestHeights(coordinates, this, [&answer](const TerrainHeights& result) { answer = result; });
    QTRY_COMPARE_WITH_TIMEOUT(scripted.server.replies.count(), 1, TestTimeout::mediumMs());

    // A vehicle's terrain handler polls. Its tile is the only one the request does not hold: were
    // it dropped as it loads to make up for those held, every poll would load it again
    std::optional<TerrainHeights> heights;
    QTRY_VERIFY_WITH_TIMEOUT((heights = scripted.terrain.heightsIfLoaded({polled})).has_value(), TestTimeout::mediumMs());
    QVERIFY(heights->ok());
    QVERIFY(!answer.has_value());

    scripted.server.replies.first()->finishNormally();
    QTRY_VERIFY_WITH_TIMEOUT(answer.has_value(), TestTimeout::mediumMs());
    QVERIFY(answer->ok());
    QCOMPARE(answer->heights, QList<double>(coordinates.count(), 0.0));
}

UT_REGISTER_TEST(TerrainElevationTest)
