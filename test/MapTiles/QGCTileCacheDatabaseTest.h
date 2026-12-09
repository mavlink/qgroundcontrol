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
    void _testResetDatabase();
    void _testComputeTotals();
    void _testComputeSetTotalsDefault();
    void _testPruneCache();
    void _testUpdateTileDownloadState();
    void _testExportImportReplace();
    void _testGetTileDownloadList();
    void _testImportSetsMerge();
    void _testComputeSetTotalsNonDefault();
    void _testSaveDuplicateTile();
    void _testOperationsAfterDisconnect();
    void _testPruneCacheCleansSetTiles();
    void _testDeleteTileSetCleansTiles();
    void _testUpdateDataVersion();
    void _testUpdateDataVersionKeepsTheTilesWhenTheVersionIsNotWritten();
    void _testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong_data();
    void _testTilesDeletedForTheirDataVersionTakeTheirOfflineSetsAlong();
    void _testInitKeepsTheCacheWhenDataVersionsCannotBeCreated();
    void _testImportLeavesOutTerrainOfUnknownVersion_data();
    void _testImportLeavesOutTerrainOfUnknownVersion();
    void _testMergeThatOnlyLeavesOutTerrainIsNotAnError();
    void _testMergeOfAFileWithNoTilesNamesTheElevationSetItLeavesOut();
    void _testReplaceImportThatCannotDropUnknownTerrainLeavesNoTiles();
    void _testReplaceImportThatCannotBeResetIsDiscarded();
    void _testReplaceImportThatCannotRestoreItsVersionsIsDiscarded();
    void _testImportSetsMergeDeduplicatesName();
    void _testGetTileDownloadListBatch();
    void _testSaveTileLinksToDifferentSet();
    void _testExportImportNoLingeringConnections();
    void _testCreateTileSet();
    void _testCreateTileSetQueuesTheWorldTileAtZoomZero();
    void _testDeleteBingNoTileTiles();
    void _testDeleteDefaultSetInvalidatesCache();
    void _testPruneCacheMultipleBatches();
    void _testInitDeletesTilesAndTileSetsOfRetiredProviders();
    void _testSchemaVersionSetOnFreshDB();
    void _testSchemaVersionResetsLegacyDB();
    void _testSaveTileTypeStoredAsInteger();
    void _testCreateTileSetTypeStoredAsInteger();
    void _testCreateTileSetUnknownTypeFails();
    void _testTablesExist();
    void _testTilesTableColumns();
    void _testTileSetsTableColumns();
    void _testSetTilesTableColumns();
    void _testTilesDownloadTableColumns();
    void _testIndexesExist();
    void _testForeignKeyCascadeDelete();

private:
    std::unique_ptr<QGCTileCacheDatabase> _createInitializedDB(QTemporaryDir &tempDir);
    void _insertTileSet(QGCTileCacheDatabase* db, const QString& name, quint64& outSetID);
    void _insertDownloadRecord(QGCTileCacheDatabase* db, quint64 setID, const QString& hash, int state = 0);
    void _linkTileToSet(QGCTileCacheDatabase* db, quint64 tileID, quint64 setID);
};
