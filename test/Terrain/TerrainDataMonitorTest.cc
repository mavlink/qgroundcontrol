#include "TerrainDataMonitorTest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "TerrainDataMonitor.h"

using namespace std::chrono_literals;

namespace {

/// A monitor whose server and tile cache answer as they are told to
class ScriptedTerrainDataMonitor : public TerrainDataMonitor
{
public:
    explicit ScriptedTerrainDataMonitor(std::optional<bool> tilesDeleted)
        : _tilesDeleted(tilesDeleted)
    {}

    /// What the server answers to each check in turn; nothing when it is not reached
    QList<std::optional<QByteArray>> fetches;
    QStringList versionsGiven;

    void check() { _check(); }

    std::chrono::milliseconds nextCheckDelay() const { return _checkTimer.intervalAsDuration(); }

protected:
    void _fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done) override
    {
        done(fetches.takeFirst());
    }

    void _updateCachedVersion(const QString& version,
                              std::function<void(std::optional<bool> tilesDeleted)> done) override
    {
        versionsGiven.append(version);
        done(_tilesDeleted);
    }

private:
    const std::optional<bool> _tilesDeleted;
};

/// The monitor as shipped, with its tile cache reachable
class RealCacheMonitor : public TerrainDataMonitor
{
public:
    using TerrainDataMonitor::_updateCachedVersion;
};

}  // namespace

void TerrainDataMonitorTest::_testNoticeWhenTilesWereDiscarded_data()
{
    QTest::addColumn<QByteArray>("tileJson");
    QTest::addColumn<QString>("expectedMessage");

    QTest::newRow("info notice")
        << QByteArray(R"({"version": "1.0.1", "notice": {"severity": "info", "text": "Finer coastlines"}})")
        << QStringLiteral(
               "^(?!.*stored on a vehicle).*Terrain Data Updated.*updated to version 1\\.0\\.1"
               ".*What changed: Finer coastlines.*downloaded was removed.*Offline map sets that were complete download "
               "their terrain");
    QTest::newRow("critical notice")
        << QByteArray(R"({"version": "1.0.1", "notice": {"severity": "critical", "text": "Re-plan near Aragats"}})")
        << QStringLiteral(
               "Terrain Data Corrected.*error.*corrected in version 1\\.0\\.1"
               ".*What changed: Re-plan near Aragats.*downloaded was removed.*Offline map sets that were complete "
               "download their terrain"
               ".*stored on a vehicle");
    // Tiles are never discarded silently, even when the publisher said nothing
    QTest::newRow("no notice") << QByteArray(R"({"version": "1.0.1"})")
                               << QStringLiteral(
                                      "^(?!.*What changed).*Terrain Data Updated"
                                      ".*updated to version 1\\.0\\.1.*downloaded was removed"
                                      ".*Offline map sets that were complete download their terrain");
}

void TerrainDataMonitorTest::_testNoticeWhenTilesWereDiscarded()
{
    QFETCH(QByteArray, tileJson);
    QFETCH(QString, expectedMessage);

    ScriptedTerrainDataMonitor monitor(true /* tilesDeleted */);
    QSignalSpy changedSpy(&monitor, &TerrainDataMonitor::dataVersionChanged);

    expectAppMessage(QRegularExpression(expectedMessage));
    monitor.processTileJson(tileJson);
    verifyExpectedLogMessage();

    QCOMPARE(monitor.versionsGiven, QStringList{QStringLiteral("1.0.1")});
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(changedSpy.first().first().toString(), QStringLiteral("1.0.1"));
}

void TerrainDataMonitorTest::_testNothingIsAnnouncedWhenNoTilesWereDiscarded()
{
    const QByteArray tileJson(R"({"version": "1.0.1", "notice": {"severity": "critical", "text": "Re-plan"}})");

    // The cache held this version already, or held no terrain: telling a user that terrain they
    // never downloaded was removed would be false
    ScriptedTerrainDataMonitor untouched(false /* tilesDeleted */);
    QSignalSpy untouchedSpy(&untouched, &TerrainDataMonitor::dataVersionChanged);
    untouched.processTileJson(tileJson);
    QCOMPARE(untouchedSpy.count(), 0);

    // The cache could not record the version: it kept its tiles, and the next check asks again
    ScriptedTerrainDataMonitor failing(std::nullopt);
    QSignalSpy failingSpy(&failing, &TerrainDataMonitor::dataVersionChanged);
    for (int check = 0; check < 2; check++) {
        expectLogMessage("Terrain.TerrainDataMonitor", QtWarningMsg,
                         QRegularExpression(QStringLiteral("did not record")));
        failing.processTileJson(tileJson);
        verifyExpectedLogMessage();
    }
    QCOMPARE(failing.versionsGiven.count(), 2);
    QCOMPARE(failingSpy.count(), 0);
}

void TerrainDataMonitorTest::_testAVersionReplacedDuringTheSessionIsSignalled()
{
    // With persistence disabled the cache never holds the tiles a session decoded, so it has
    // none to delete. Whatever decoded them must still drop them, and no dialog claims that
    // downloaded terrain was removed.
    ScriptedTerrainDataMonitor monitor(false /* tilesDeleted */);
    QSignalSpy changedSpy(&monitor, &TerrainDataMonitor::dataVersionChanged);

    monitor.processTileJson(R"({"version": "1.0.0"})");
    monitor.processTileJson(R"({"version": "1.0.0"})");
    QCOMPARE(changedSpy.count(), 0);

    // A tile requested before this point may be of the version that was replaced
    const int generationBefore = monitor.dataGeneration();
    QVERIFY(!monitor.tileMayBeReplaced(generationBefore));

    monitor.processTileJson(R"({"version": "1.0.1"})");
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(changedSpy.first().first().toString(), QStringLiteral("1.0.1"));
    QVERIFY(monitor.tileMayBeReplaced(generationBefore));
    QVERIFY(!monitor.tileMayBeReplaced(monitor.dataGeneration()));
}

void TerrainDataMonitorTest::_testUnusableTileJsonNeverReachesTheCache()
{
    ScriptedTerrainDataMonitor monitor(true /* tilesDeleted */);

    // The log tells an answer from something other than the server, such as an error page served
    // with HTTP 200, from a published document that is wrong
    const QList<std::pair<QByteArray, QString>> unusable = {
        {QByteArray("<html>Service unavailable</html>"), QStringLiteral("is not JSON")},
        {QByteArray(R"({"name": "x"})"), QStringLiteral("has no version")},
    };
    for (const auto& [tileJson, warning] : unusable) {
        expectLogMessage("Terrain.TerrainDataMonitor", QtWarningMsg, QRegularExpression(warning));
        monitor.processTileJson(tileJson);
        verifyExpectedLogMessage();
    }

    QVERIFY(monitor.versionsGiven.isEmpty());
}

void TerrainDataMonitorTest::_testAnUnreachableServerIsRetriedSooner()
{
    ScriptedTerrainDataMonitor monitor(false /* tilesDeleted */);
    const QByteArray tileJson(R"({"version": "1.0.1"})");
    // QGC started before the network was up, which then stays away for a while
    monitor.fetches = {std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                       std::nullopt, std::nullopt, std::nullopt, tileJson,     std::nullopt};

    QList<std::chrono::milliseconds> delays;
    monitor.start();
    delays.append(monitor.nextCheckDelay());
    while (!monitor.fetches.isEmpty()) {
        monitor.check();
        delays.append(monitor.nextCheckDelay());
    }

    // Twice as long each time, never rarer than the routine check; once reached, the routine
    // check; and from the start again when the server is next out of reach
    const QList<std::chrono::milliseconds> expected = {1min, 2min, 4min, 8min, 16min, 32min, 60min, 60min, 60min, 1min};
    QCOMPARE(delays, expected);
    QCOMPARE(monitor.versionsGiven, QStringList{QStringLiteral("1.0.1")});

    // start() is for the application's boot only
    monitor.fetches = {tileJson};
    monitor.start();
    QCOMPARE(monitor.fetches.count(), 1);
}

void TerrainDataMonitorTest::_testTheTileCacheReportsWhetherItDiscardedTiles()
{
    RealCacheMonitor monitor;
    QGCMapEngine* const engine = getQGCMapEngine();
    engine->ensureInitialized();
    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);

    QList<std::optional<bool>> results;
    const auto update = [&](const QString& version) {
        monitor._updateCachedVersion(version, [&](std::optional<bool> tilesDeleted) { results.append(tilesDeleted); });
    };

    // Whatever an earlier test left in this run's cache goes with the first version
    update(QStringLiteral("0.0.1"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 1, TestTimeout::mediumMs());
    QVERIFY(results.last().has_value());

    auto* tile = new QGCCacheTile(UrlFactory::getTileHash(terrain, 1, 1, 13), QByteArray(100, 'T'),
                                  QStringLiteral("png"), terrain);
    QVERIFY(engine->addTask(new QGCSaveTileTask(tile)));

    update(QStringLiteral("0.0.2"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(results.last(), std::optional<bool>(true));

    // A version that differs is nothing to report once no tile of the old one is left
    update(QStringLiteral("0.0.3"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 3, TestTimeout::mediumMs());
    QCOMPARE(results.last(), std::optional<bool>(false));
}

UT_REGISTER_TEST(TerrainDataMonitorTest, TestLabel::Unit, TestLabel::Terrain)
