#include "TerrainDataMonitorTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QScopedPointer>
#include <QtTest/QSignalSpy>

#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "ScriptedTerrainDataMonitor.h"
#include "TerrainDataMonitor.h"

namespace {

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
    QTest::addColumn<bool>("tilesDeleted");
    QTest::addColumn<QStringList>("deletedTileSets");
    QTest::addColumn<QString>("expectedMessage");

    const QString always = QStringLiteral("Terrain Data Corrected.*error.*corrected in version 1\\.0\\.1");
    const QString tilesRemoved = QStringLiteral(".*may hold the error and was removed");
    const QString setsRemoved =
        QStringLiteral(".*offline terrain tile sets were removed: Home Elevation, Field Elevation\\.");
    const QString leftToDo = QStringLiteral(".*stored on a vehicle");
    const QStringList tileSets{QStringLiteral("Home Elevation"), QStringLiteral("Field Elevation")};

    QTest::newRow("notice") << QByteArray(R"({"version": "1.0.1", "notice": {"text": "Re-plan near Aragats"}})") << true
                            << QStringList()
                            << QStringLiteral("^(?!.*tile sets were removed).*") + always +
                                   QStringLiteral(".*What changed: Re-plan near Aragats") + tilesRemoved + leftToDo;
    // Tiles are never discarded silently, even when the publisher said nothing
    QTest::newRow("no notice") << QByteArray(R"({"version": "1.0.1"})") << true << QStringList()
                               << QStringLiteral("^(?!.*What changed).*") + always + tilesRemoved + leftToDo;
    // Nothing downloads their terrain again: their user has to know which to create anew
    QTest::newRow("offline tile sets deleted")
        << QByteArray(R"({"version": "1.0.1"})") << true << tileSets << always + tilesRemoved + setsRemoved + leftToDo;
    // Sets that had yet to download their first tile: no terrain was removed, and saying so would be false
    QTest::newRow("only empty offline tile sets deleted")
        << QByteArray(R"({"version": "1.0.1"})") << false << tileSets
        << QStringLiteral("^(?!.*may hold the error).*") + always + setsRemoved + leftToDo;
}

void TerrainDataMonitorTest::_testNoticeWhenTilesWereDiscarded()
{
    QFETCH(QByteArray, tileJson);
    QFETCH(bool, tilesDeleted);
    QFETCH(QStringList, deletedTileSets);
    QFETCH(QString, expectedMessage);

    ScriptedTerrainDataMonitor monitor(
        TerrainCacheUpdate{.tilesDeleted = tilesDeleted, .deletedTileSets = deletedTileSets});
    monitor.fetches = {tileJson};
    QSignalSpy changedSpy(&monitor, &TerrainDataMonitor::dataVersionChanged);

    expectAppMessage(QRegularExpression(expectedMessage));
    monitor.check();
    verifyExpectedLogMessage();

    QCOMPARE(monitor.versionsGiven, QStringList{QStringLiteral("1.0.1")});
    // Only tiles can have been decoded: whatever did so drops them
    QCOMPARE(changedSpy.count(), tilesDeleted ? 1 : 0);
    QVERIFY(monitor.versionChecked());
}

void TerrainDataMonitorTest::_testNothingIsAnnouncedWhenNoTilesWereDiscarded()
{
    // The cache held this version already, or held no terrain: telling a user that terrain they
    // never downloaded was removed would be false
    ScriptedTerrainDataMonitor untouched;
    QSignalSpy untouchedSpy(&untouched, &TerrainDataMonitor::dataVersionChanged);
    untouched.succeedCheck();
    QCOMPARE(untouchedSpy.count(), 0);
    QVERIFY(untouched.versionChecked());

    // The cache could not record the version: it kept its tiles, which are still not known to be
    // of the published version
    ScriptedTerrainDataMonitor failing(std::nullopt);
    QSignalSpy failingSpy(&failing, &TerrainDataMonitor::dataVersionChanged);
    expectLogMessage("Terrain.TerrainDataMonitor", QtWarningMsg, QRegularExpression(QStringLiteral("did not record")));
    failing.succeedCheck();
    verifyExpectedLogMessage();
    QCOMPARE(failing.versionsGiven.count(), 1);
    QCOMPARE(failingSpy.count(), 0);
    QVERIFY(!failing.versionChecked());
}

void TerrainDataMonitorTest::_testUnusableTileJsonNeverReachesTheCache()
{
    ScriptedTerrainDataMonitor monitor(TerrainCacheUpdate{.tilesDeleted = true, .deletedTileSets = {}});

    // The log tells an answer from something other than the server, such as an error page served
    // with HTTP 200, from a published document that is wrong
    const QList<std::pair<QByteArray, QString>> unusable = {
        {QByteArray("<html>Service unavailable</html>"), QStringLiteral("is not JSON")},
        {QByteArray(R"({"name": "x"})"), QStringLiteral("has no version")},
    };
    for (const auto& [tileJson, warning] : unusable) {
        monitor.fetches = {tileJson};
        expectLogMessage("Terrain.TerrainDataMonitor", QtWarningMsg, QRegularExpression(warning));
        monitor.check();
        verifyExpectedLogMessage();
    }

    QVERIFY(monitor.versionsGiven.isEmpty());
    QVERIFY(!monitor.versionChecked());
}

void TerrainDataMonitorTest::_testTheVersionIsCheckedAgainOnlyWhenAskedFor()
{
    ScriptedTerrainDataMonitor monitor;
    QList<bool> answers;
    const auto answer = [&answers](bool versionChecked) { answers.append(versionChecked); };

    // QGC started before the network was up: nothing tries again by itself
    monitor.fetches = {std::nullopt};
    monitor.check();
    QCOMPARE(monitor.fetchCount, 1);
    QVERIFY(!monitor.versionChecked());

    // Whatever needs a tile from the network asks, and waits for the answer of one check
    monitor.whenVersionChecked(this, answer);
    monitor.whenVersionChecked(this, answer);
    {
        QObject gone;
        monitor.whenVersionChecked(&gone, answer);
    }
    monitor.check();
    QCOMPARE(monitor.fetchCount, 2);
    QVERIFY(answers.isEmpty());
    monitor.answerHeldCheck(std::nullopt);
    QCOMPARE(answers, (QList<bool>{false, false}));

    monitor.whenVersionChecked(this, answer);
    QCOMPARE(monitor.fetchCount, 3);
    monitor.answerHeldCheck(QByteArray(R"({"version": "1.0.1"})"));
    QCOMPARE(answers, (QList<bool>{false, false, true}));
    QVERIFY(monitor.versionChecked());

    // Once checked, the version is not asked for again in this session
    monitor.check();
    monitor.whenVersionChecked(this, answer);
    QCOMPARE(monitor.fetchCount, 3);
    QCOMPARE(answers, (QList<bool>{false, false, true, true}));
    QCOMPARE(monitor.versionsGiven, QStringList{QStringLiteral("1.0.1")});
}

void TerrainDataMonitorTest::_testTheTileCacheReportsWhatItDiscarded()
{
    RealCacheMonitor monitor;
    QGCMapEngine* const engine = getQGCMapEngine();
    engine->ensureInitialized();
    const QString terrain = QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey);

    QList<std::optional<TerrainCacheUpdate>> results;
    const auto update = [&](const QString& version) {
        monitor._updateCachedVersion(
            version, [&](std::optional<TerrainCacheUpdate> cacheUpdate) { results.append(cacheUpdate); });
    };

    // Whatever an earlier test left in this run's cache goes with the first version
    update(QStringLiteral("0.0.1"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 1, TestTimeout::mediumMs());
    QVERIFY(results.last().has_value());

    // Terrain that was only looked at, and an offline tile set that holds some
    QVERIFY(engine->addTask(new QGCSaveTileTask(new QGCCacheTile(
        UrlFactory::getTileHash(terrain, 1, 1, 13), QByteArray(100, 'T'), QStringLiteral("png"), terrain))));
    const QString setName = QStringLiteral("Monitor Test Elevation");
    QGCCachedTileSet* const tileSet = new QGCCachedTileSet(setName);
    tileSet->setMapTypeStr(terrain);
    tileSet->setType(terrain);
    tileSet->setTopleftLat(10.021);
    tileSet->setTopleftLon(40.02);
    tileSet->setBottomRightLat(10.02);
    tileSet->setBottomRightLon(40.021);
    tileSet->setMinZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setMaxZoom(QGCTerrainElevationProvider::kMaxZoom);
    tileSet->setTotalTileCount(1);
    bool saved = false;
    QGCCreateTileSetTask* const createTask = new QGCCreateTileSetTask(tileSet);
    (void) connect(createTask, &QGCCreateTileSetTask::tileSetSaved, this, [&saved]() { saved = true; });
    QVERIFY(engine->addTask(createTask));
    QTRY_VERIFY_WITH_TIMEOUT(saved, TestTimeout::mediumMs());
    const QScopedPointer<QGCCachedTileSet> tileSetOwner(tileSet);
    QVERIFY(engine->addTask(
        new QGCSaveTileTask(new QGCCacheTile(UrlFactory::getTileHash(terrain, 2, 2, 13), QByteArray(100, 'T'),
                                             QStringLiteral("png"), terrain, tileSet->id()))));

    update(QStringLiteral("0.0.2"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 2, TestTimeout::mediumMs());
    QVERIFY(results.last().has_value());
    QVERIFY(results.last()->tilesDeleted);
    QCOMPARE(results.last()->deletedTileSets, QStringList{setName});

    // A version that differs is nothing to report once no tile of the old one is left
    update(QStringLiteral("0.0.3"));
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 3, TestTimeout::mediumMs());
    QVERIFY(results.last().has_value());
    QVERIFY(!results.last()->tilesDeleted);
    QVERIFY(results.last()->deletedTileSets.isEmpty());
}

UT_REGISTER_TEST(TerrainDataMonitorTest, TestLabel::Unit, TestLabel::Terrain)
