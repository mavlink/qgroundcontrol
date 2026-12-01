#pragma once

#include "UnitTest.h"

class QGCMapEngineManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _importArchiveRejectsInvalidInput();
    void _importArchiveNoTileDatabase();
    void _importArchiveRejectsWhenAlreadyImporting();
    void _importTellsTheUserOfTerrainItLeftOut();
    void _newSetTileCountIncludesEveryZoomOfItsTerrain();
    void _listedTileSetsKeepTheirObjects();
    void _tileSetsDeletedForTheirDataVersionLeaveTheList();
    void _deletingATileSetStopsItsDownload();
};
