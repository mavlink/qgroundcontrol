#pragma once

#include "UnitTest.h"

class QGCMapEngineManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _importWithoutTileCacheEnds();
    void _importArchiveRejectsInvalidInput();
    void _importArchiveRejectsWhenAlreadyImporting();
    UT_PARAMETERIZED_TEST(_importArchive);
    UT_PARAMETERIZED_TEST(_failedImportOrExportEnds);
    UT_PARAMETERIZED_TEST(_exportAddsMissingExtension);
    void _importTellsTheUserOfTerrainItLeftOut();
    void _importedMBTilesFileIsATileSetOfItsName();
    void _newSetTileCountIncludesEveryZoomOfItsTerrain();
    void _listedTileSetsKeepTheirObjects();
    void _tileSetsDeletedForTheirDataVersionLeaveTheList();
    void _deletingATileSetStopsItsDownload();
    void _importDuringADownload_data();
    void _importDuringADownload();
    void _clearingTheCacheLeavesTileSetsAndTheirDownloads();
    void _providerAndTypeSelectEveryMap();
    void _chosenMapFollowsSettingsThatNameAMap();
    void _savedSettingsThatNameNoMapAreRepaired_data();
    void _savedSettingsThatNameNoMapAreRepaired();
};
