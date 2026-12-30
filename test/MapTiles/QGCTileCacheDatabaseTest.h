#pragma once

#include <memory>

#include "UnitTest.h"

class QGCTileCacheDatabase;

class QGCTileCacheDatabaseTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testInitWithValidPath();
    void _testInitWithEmptyPath();
    void _testConnectDisconnect();
    void _testDefaultTileSetCreated();
    void _testSaveTileAndGetTile();
    void _testGetTileNotFound();
    void _testFindTile();
    void _testGetTileSetsMultiple();
    void _testRenameTileSet();
    void _testFindTileSetID();
    void _testDeleteTileSet();
    void _testDeleteCachedTilesKeepsOfflineSets();
    void _testComputeTotals();
    void _testComputeSetTotalsDefault();
    void _testPruneCache();
    void _testPruneCacheKeepsTilesUsedLately();
    void _testMarkTileUsedWritesOnlyWhatAPruneNeeds_data();
    void _testMarkTileUsedWritesOnlyWhatAPruneNeeds();
    void _testUpdateTileDownloadState();
    void _missingTilesBelongToTheirOfflineSet();
    void _testExportImportReplace();
    void _testFailedExportKeepsTheEarlierFile_data();
    void _testFailedExportKeepsTheEarlierFile();
    void _testGetTileDownloadList();
    void _testImportSetsMerge();
    void _testFailedMergeKeepsTheCache_data();
    void _testFailedMergeKeepsTheCache();
    void _testComputeSetTotalsNonDefault();
    void _testSaveDuplicateTile();
    void _testOperationsAfterDisconnect();
    void _testPruneCacheCleansSetTiles();
    void _testDeleteTileSetCleansTiles();
    void _testDeleteTileSetOfMoreTilesThanAStatementHasParameters();
    void _testDeletedTilesGiveTheirSpaceBack_data();
    void _testDeletedTilesGiveTheirSpaceBack();
    void _testUpdateDataVersion();
    void _testUpdateDataVersionKeepsTheTilesWhenTheVersionIsNotWritten();
    void _testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong_data();
    void _testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong();
    void _testInitKeepsTheCacheWhenDataVersionsCannotBeCreated();
    void _testImportLeavesOutTerrainOfUnknownVersion_data();
    void _testImportLeavesOutTerrainOfUnknownVersion();
    void _testMergeThatOnlyLeavesOutTerrainIsNotAnError();
    void _testMergeOfAFileWithNoTilesNamesTheElevationSetItLeavesOut();
    void _importSkipsRetiredProviders_data();
    void _importSkipsRetiredProviders();
    void _testFailedReplaceImportKeepsTheCache_data();
    void _testFailedReplaceImportKeepsTheCache();
    void _testInterruptedReplaceImportKeepsTheCache();
    void _testImportSetsMergeDeduplicatesName();
    void _testGetTileDownloadListBatch();
    void _testSaveTileLinksToDifferentSet();
    void _testExportImportNoLingeringConnections();
    void _testImportMBTiles();
    void _overlappingImportedMapsKeepTheirImages_data();
    void _overlappingImportedMapsKeepTheirImages();
    void _testCreditOfAnImportedMapStaysWithItsTileSet_data();
    void _testCreditOfAnImportedMapStaysWithItsTileSet();
    void _testImportMBTilesWithoutBoundsHasTheAreaOfItsTiles_data();
    void _testImportMBTilesWithoutBoundsHasTheAreaOfItsTiles();
    void _testImportMBTilesInPlaceOfTheCache_data();
    void _testImportMBTilesInPlaceOfTheCache();
    void _testCreateTileSet();
    void _testCreateTileSetQueuesTheWorldTileAtZoomZero();
    void _testTilesWithoutSourceGetOne();
    void _testDeleteBingNoTileTiles();
    void _testDeleteDefaultSetInvalidatesCache();
    void _testPruneCacheMultipleBatches();
    void _testInitDeletesTilesAndTileSetsOfRetiredProviders();
    void _testSchemaVersionSetOnFreshDB();
    void _testSchemaVersionResetsLegacyDB();
    void _testSaveTileTypeStoredAsInteger();
    void _testCreateTileSetTypeStoredAsInteger();
    void _testCreateTileSetUnknownTypeFails();
    void _testSchema();
    void _testForeignKeyCascadeDelete();

private:
    std::unique_ptr<QGCTileCacheDatabase> _createInitializedDB();
    void _insertTileSet(QGCTileCacheDatabase* db, const QString& name, quint64& outSetID);
    void _insertDownloadRecord(QGCTileCacheDatabase* db, quint64 setID, const QString& hash, int state = 0);
    void _setTileDate(QGCTileCacheDatabase* db, const QString& hash, qint64 date);
    void _linkTileToSet(QGCTileCacheDatabase* db, quint64 tileID, quint64 setID);
};
