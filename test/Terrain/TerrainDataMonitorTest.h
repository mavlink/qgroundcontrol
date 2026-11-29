#pragma once

#include "UnitTest.h"

class TerrainDataMonitorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testNoticeWhenTilesWereDiscarded_data();
    void _testNoticeWhenTilesWereDiscarded();
    void _testNothingIsAnnouncedWhenNoTilesWereDiscarded();
    void _testAVersionReplacedDuringTheSessionIsSignalled();
    void _testUnusableTileJsonNeverReachesTheCache();
    void _testAnUnreachableServerIsRetriedSooner();
    void _testTheTileCacheReportsWhetherItDiscardedTiles();
};
