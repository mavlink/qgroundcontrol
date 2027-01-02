#pragma once

#include "BaseClasses/TerrainTest.h"

class TerrainElevationTest : public TerrainTest
{
    Q_OBJECT

private slots:
    void _testHeights();
    void _testHeightsIfLoaded();
    void _testOutsideCoverage();
    void _testPathHeights();
    void _testPathNeedsTwoCoordinates();
    void _testTiles();
    void _testTileOutOfReachIsLeftOutUntilItLoads();
    void _testTileLeftOutForTheVersionCheckIsAnnounced();
    void _testCancelledAndOrphanedRequestsAreNotAnswered();
    void _testCallbackMayRequestAgain();
    void _testTileFromNetworkWaitsForTheVersionCheck();
    void _testUndecodableCachedTileIsFetchedAgain();
    void _testTileOutOfReach_data();
    void _testTileOutOfReach();
    void _testTileDoesNotWaitForACheckAfterOneFailed();
    void _testNeighborOutOfReachIsDoneWithout();
    void _testNeighborThatFailedIsNotWaitedForAgain();
    void _testNeighborDoesNotWaitForACheckAfterOneFailed();
    void _testDownloadsAreLimited();
    void _testDataVersionChangeDropsDecodedTiles();
    void _testDecodedTilesAreBounded();
    void _testPendingRequestDoesNotCostAPollItsTile();
};
