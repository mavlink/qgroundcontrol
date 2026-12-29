#include "OfflineMapSetInfoUITest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "Fact.h"
#include "GeoMapCamera.h"
#include "ManualScheduler.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "TileServerPauses.h"
#include "UnitTestTileGenerator.h"

UT_REGISTER_TEST(OfflineMapSetInfoUITest)

void OfflineMapSetInfoUITest::_setInfoShowsRegionZoomAndCounts()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Info"));
    const quint64 setID = seedTileSet(spec);
    QVERIFY(setID != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openSetInfo(spec.name);
    QVERIFY(editor);

    // The set's region is outlined and the view fit to it
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_boundary"), true, QStringLiteral("set region")));
    GeoMapCamera* const cam = editorCamera(editor);
    QVERIFY(cam);
    const QGeoCoordinate regionCenter((spec.topLeftLat + spec.bottomRightLat) / 2, (spec.topLeftLon + spec.bottomRightLon) / 2);
    QTRY_VERIFY2_WITH_TIMEOUT(cam->center().distanceTo(regionCenter) < 500.0,
                              qPrintable(QStringLiteral("view not fit to the set region, camera at %1").arg(cam->center().toString())), TestTimeout::mediumMs());

    // The editor previews the set's own imagery
    QCOMPARE(editor->property("mapType").toString(), spec.mapType);
    QVERIFY(verifyText(QStringLiteral("offlineMapEditor_infoMapType"), QStringLiteral("(%1)").arg(spec.mapType), QStringLiteral("set map type")));

    // Zoom range and counts of a partial set, which can resume but not cancel
    QVERIFY(verifyText(QStringLiteral("offlineMapEditor_infoZoomLevels"), QStringLiteral("%1 - %2").arg(spec.minZoom).arg(spec.maxZoom), QStringLiteral("zoom range")));
    QQuickItem* const totalLabel = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_infoTotal"));
    QVERIFY(totalLabel);
    QTRY_VERIFY2_WITH_TIMEOUT(totalLabel->property("text").toString().startsWith(QStringLiteral("%1 (").arg(spec.totalTileCount)),
                              qPrintable(QStringLiteral("total shows %1").arg(totalLabel->property("text").toString())), TestTimeout::mediumMs());
    QQuickItem* const downloadedLabel = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_infoDownloaded"));
    QVERIFY(downloadedLabel);
    QTRY_VERIFY2_WITH_TIMEOUT(downloadedLabel->property("text").toString().startsWith(QStringLiteral("%1 (").arg(spec.savedTileCount)),
                              qPrintable(QStringLiteral("downloaded shows %1").arg(downloadedLabel->property("text").toString())), TestTimeout::mediumMs());
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_resumeButton"), true, QStringLiteral("partial set")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_cancelDownloadButton"), false, QStringLiteral("not downloading")));

    // Cancel closes the editor without touching the set
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_infoCloseButton")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));

    stopUI();
}

void OfflineMapSetInfoUITest::_setInfoBoundaryWiderThan180()
{
    // Eastward from -170 to 170 is 340 degrees: the outline must stay on the set's own region,
    // not the complementary 20-degree strip the short-way edge unwrap would draw
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Wide"));
    spec.topLeftLon = -170.0;
    spec.bottomRightLon = 170.0;
    QVERIFY(seedTileSet(spec) != 0);
    // A full-world set must not collapse onto one meridian
    SeededTileSet fullSpec;
    fullSpec.name = uniqueSetName(QStringLiteral("UITest FullWorld"));
    fullSpec.topLeftLon = -180.0;
    fullSpec.bottomRightLon = 180.0;
    QVERIFY(seedTileSet(fullSpec) != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openSetInfo(spec.name);
    QVERIFY(editor);

    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_boundary"), true, QStringLiteral("wide set region")));
    QQuickItem* boundary = findItem(_rootItem, QStringLiteral("offlineMapEditor_boundary"));
    QVERIFY(boundary);
    // North and south edges carry a midpoint each, keeping every segment shorter than 180 degrees
    QCOMPARE(boundary->property("coordinates").toList().size(), 6);

    // The view is fit to the eastward extent: its center is at longitude 0, not on the far side
    GeoMapCamera* const cam = editorCamera(editor);
    QVERIFY(cam);
    const QGeoCoordinate regionCenter((spec.topLeftLat + spec.bottomRightLat) / 2, 0.0);
    QTRY_VERIFY2_WITH_TIMEOUT(cam->center().distanceTo(regionCenter) < 50000.0,
                              qPrintable(QStringLiteral("view not fit to the wide region, camera at %1").arg(cam->center().toString())), TestTimeout::mediumMs());

    // The 360-degree set gets two midpoints per edge, keeping every segment shorter than 180 degrees
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_infoCloseButton")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));
    QVERIFY(openSetInfo(fullSpec.name));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_boundary"), true, QStringLiteral("full-world region")));
    boundary = findItem(_rootItem, QStringLiteral("offlineMapEditor_boundary"));
    QVERIFY(boundary);
    QCOMPARE(boundary->property("coordinates").toList().size(), 8);

    stopUI();
}

void OfflineMapSetInfoUITest::_setInfoRenamePersists()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Rename A"));
    QVERIFY(seedTileSet(spec) != 0);
    const QString newName = uniqueSetName(QStringLiteral("UITest Rename B"));

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(spec.name));

    QQuickItem* const nameField = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_infoSetName"));
    QVERIFY(nameField);
    QVERIFY(nameField->setProperty("text", newName));
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_infoOkButton")));

    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));
    QTRY_VERIFY2_WITH_TIMEOUT(listedSetByName(newName) != nullptr, "renamed set not listed", TestTimeout::mediumMs());
    QVERIFY2(!listedSetByName(spec.name), "old name still listed");
    QVERIFY(findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_") + newName, QStringLiteral("settingsPageFlickable")));

    stopUI();
}

void OfflineMapSetInfoUITest::_setInfoDeleteRemovesSet_data()
{
    QTest::addColumn<int>("savedTileCount");

    QTest::newRow("with a tile") << 1;
    QTest::newRow("never got a tile") << 0;
}

void OfflineMapSetInfoUITest::_setInfoDeleteRemovesSet()
{
    QFETCH(int, savedTileCount);

    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Delete"));
    spec.savedTileCount = savedTileCount;
    const quint64 setID = seedTileSet(spec);
    QVERIFY(setID != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(spec.name));

    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_deleteButton"), true, QStringLiteral("set of the user")));
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_deleteButton")));
    QVERIFY(waitForDialog(QStringLiteral("Confirm Delete")));
    QVERIFY(acceptDialog());

    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));
    QTRY_VERIFY2_WITH_TIMEOUT(!listedSetByName(spec.name), "deleted set still listed", TestTimeout::mediumMs());
    QVERIFY(verifyVisibility(QStringLiteral("offlineMaps_setRow_") + spec.name, false, QStringLiteral("deleted set's row")));
    untrackSet(setID);

    stopUI();
}

void OfflineMapSetInfoUITest::_setInfoResumeDownloadCompletes()
{
    // The seeded bounds are one tile per zoom: 3 pending tiles plus the 1 seeded = the stored total
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Resume"));
    QVERIFY(seedTileSet(spec) != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));

    // The page lists the tile sets asynchronously
    QVERIFY(UnitTestTileGenerator::waitForTileCache());
    QGCCachedTileSet* listed = nullptr;
    QTRY_VERIFY2_WITH_TIMEOUT((listed = listedSetByName(spec.name)) != nullptr, "seeded set not listed", TestTimeout::mediumMs());
    _cannedTileServer.body = UnitTestTileGenerator::syntheticImageTileData();
    listed->setNetworkManager(&_cannedTileServer);

    QVERIFY(openSetInfo(spec.name));
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_resumeButton")));
    QTRY_VERIFY2_WITH_TIMEOUT(listed->complete(), qPrintable(QStringLiteral("resume never completed: %1 of %2 tiles").arg(listed->savedTileCount()).arg(listed->totalTileCount())),
                              TestTimeout::longMs());

    stopUI();
}

void OfflineMapSetInfoUITest::_setShowsThatItsDownloadWaitsForTheServer()
{
    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    TileServerPauses::setInstanceForTest(&pauses);
    const auto restorePauses = qScopeGuard([]() { TileServerPauses::setInstanceForTest(nullptr); });

    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Waiting"));
    QVERIFY(seedTileSet(spec) != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(spec.name));
    QGCCachedTileSet* const listed = listedSetByName(spec.name);
    QVERIFY(listed);
    _cannedTileServer.answers = {CannedAnswer{.error = QNetworkReply::UnknownContentError, .httpStatus = 429, .retryAfter = QByteArrayLiteral("60")}};
    _cannedTileServer.body = UnitTestTileGenerator::syntheticImageTileData();
    listed->setNetworkManager(&_cannedTileServer);

    // The page with the list of sets stays under the editor
    QQuickItem* const row = findItem(_rootItem, QStringLiteral("offlineMaps_setRow_") + spec.name);
    QVERIFY(row);
    const QQuickItem* const status = findItem(row, QStringLiteral("offlineMapInfo_status"));
    QVERIFY(status);
    const QString waiting = QStringLiteral("Waiting for the server");
    QCOMPARE_NE(status->property("text").toString(), waiting);
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_infoWaiting"), false, QStringLiteral("not downloading")));

    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_resumeButton")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_infoWaiting"), true, QStringLiteral("paused")));
    verifyExpectedLogMessage();
    QCOMPARE(status->property("text").toString(), waiting);

    QVERIFY(scheduler.advanceBy(std::chrono::seconds{60} + (TileServerPauses::kReleaseInterval * TileServerPauses::kReleaseTurns)));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_infoWaiting"), false, QStringLiteral("pause over")));
    QTRY_VERIFY_WITH_TIMEOUT(listed->complete(), TestTimeout::mediumMs());
    QCOMPARE_NE(status->property("text").toString(), waiting);

    stopUI();
}

void OfflineMapSetInfoUITest::_setOfAMapThatForbidsDownloadsCanOnlyBeDeleted()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Forbidden"));
    spec.mapType = QStringLiteral("OpenStreetMap");
    spec.savedTileCount = 0;
    QVERIFY(seedTileSet(spec) != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(spec.name));

    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_deleteButton"), true, QStringLiteral("no tile will come")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_resumeButton"), false, QStringLiteral("download not allowed")));

    stopUI();
}

void OfflineMapSetInfoUITest::_defaultSetInfo()
{
    QVERIFY(seedTileSet({.name = uniqueSetName(QStringLiteral("Offline only"))}) != 0);
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(QStringLiteral("Default Tile Set")));

    QVERIFY(verifyText(QStringLiteral("offlineMapEditor_infoMapType"), QStringLiteral("System Wide Tile Cache"), QStringLiteral("default set")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_infoDefaultSize"), true, QStringLiteral("default set")));
    QGCCachedTileSet* const cache = listedSetByName(QStringLiteral("Default Tile Set"));
    QVERIFY(cache);
    QVERIFY(cache->savedTileSize() > 0);
    QCOMPARE(cache->uniqueTileCount(), 0U);
    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_deleteButton"), false, QStringLiteral("only offline tiles")));
    QGCMapEngine::cacheTile(QStringLiteral("Bing Road"), 1, 1, 2, UnitTestTileGenerator::syntheticImageTileData(), QStringLiteral("png"));
    QTRY_COMPARE_WITH_TIMEOUT(cache->uniqueTileCount(), 1U, TestTimeout::mediumMs());
    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_deleteButton"), true, QStringLiteral("a cached tile")));
    QGCMapEngineManager::instance()->deleteTileSet(cache);
    QTRY_COMPARE_WITH_TIMEOUT(cache->uniqueTileCount(), 0U, TestTimeout::mediumMs());
    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_deleteButton"), false, QStringLiteral("cache cleared")));
    // The default set cannot be renamed and its editor only closes
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_infoOkButton"), false, QStringLiteral("default set")));
    QVERIFY(verifyProperty(QStringLiteral("offlineMapEditor_infoCloseButton"), "text", QStringLiteral("Close"), QStringLiteral("default set")));
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_infoCloseButton")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));

    stopUI();
}

void OfflineMapSetInfoUITest::_errorOpensOneDialogOverTheEditor()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openSetInfo(QStringLiteral("Default Tile Set")));

    // The settings page stays under the editor, and it is the one that reports errors
    QGCMapEngineManager::instance()->setErrorMessage(QStringLiteral("Error of this test"));
    QVERIFY(waitForDialog(QStringLiteral("Error Message")));
    QVERIFY(rejectDialog());
    QTRY_VERIFY_WITH_TIMEOUT(!dialogVisible(QStringLiteral("Error Message")), TestTimeout::shortMs());
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_infoCloseButton")));

    stopUI();
}

void OfflineMapSetInfoUITest::_setCannotBeEditedDuringImport()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    const QQuickItem* const row = findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_Default Tile Set"), QStringLiteral("settingsPageFlickable"));
    QVERIFY(row);
    QVERIFY(row->isEnabled());

    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    manager->setImportAction(QGCMapEngineManager::ImportAction::ActionImporting);
    QVERIFY(!row->isEnabled());
    manager->setImportAction(QGCMapEngineManager::ImportAction::ActionDone);
    QVERIFY(row->isEnabled());

    stopUI();
}

void OfflineMapSetInfoUITest::_elevationSetKeepsImagery()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Elevation"));
    spec.elevation = true;
    QVERIFY(seedTileSet(spec) != 0);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openSetInfo(spec.name);
    QVERIFY(editor);

    // Elevation tiles are not pictures: the editor keeps the regular map imagery over the set's region
    QCOMPARE(editor->property("mapType").toString(), QGCMapEngineManager::instance()->chosenMap());
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_boundary"), true, QStringLiteral("set region")));

    stopUI();
}
