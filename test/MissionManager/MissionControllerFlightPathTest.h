#pragma once

#include "MissionControllerTestBase.h"

class MissionControllerFlightPathTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _testFlightPathSegmentCacheReuse();
    void _testLegFromHomeStartsAtTakeoffAltitude_data();
    void _testLegFromHomeStartsAtTakeoffAltitude();
    void _testReturnLegStaysLevel_data();
    void _testReturnLegStaysLevel();
    void _itemBelowTerrainIsFlaggedAsCollision_data();
    void _itemBelowTerrainIsFlaggedAsCollision();
    void _movedLegIgnoresItsEarlierTerrain();
    void _testSegmentMidpointIsHalfwayAlongTheLeg_data();
    void _testSegmentMidpointIsHalfwayAlongTheLeg();
    void _testSurveyFollowsTheHomeAltitude();
    void _testSegmentPointFollowsTheTerrain();
    void _testReturnLegIsMeasuredStraight();
    void _testSplitSegmentTracksSegmentRebuild_data();
    void _testSplitSegmentTracksSegmentRebuild();
    void _testSplitSegmentWhenCurrentItemGainsCoordinate();
    void _testSplitSegmentNotOnLegFromHome();
};
