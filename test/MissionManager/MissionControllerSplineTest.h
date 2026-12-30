#pragma once

#include "MissionControllerTestBase.h"

class MissionControllerSplineTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _testSplineWaypointPath();
    void _testDoJumpLoopUsesSplineDistance();
    void _testSplineWaypointStraightWhenNotFlownAsSpline_data();
    void _testSplineWaypointStraightWhenNotFlownAsSpline();
    void _testSplineFollowsLoadedPlanVehicleType();
    void _testSplineTerrainProfile();
    void _testSplineAfterTakeoffStaysLevel();
    void _testSplineFromHomeStartsAtTakeoffAltitude();
    void _testSplineSampleCountGrowsWithLength();
    void _testSplineAfterLandHasNoIncomingVelocity();
    void _testDuplicateSplineWaypointCarriesNoVelocity();
    void _testSplineAfterComplexItemFollowsItsLastLeg();
    void _testTerrainSplineSamplesJoinEndpoints();
    void _testSplineSampleAltitudeUnknownWithUnknownEndpoint_data();
    void _testSplineSampleAltitudeUnknownWithUnknownEndpoint();
    void _testTerrainSplineBelowTerrainCollides();
    void _testSplineExitIgnoresNextRun();
    void _testNavigationStopBlocksSplineVelocity_data();
    void _testNavigationStopBlocksSplineVelocity();
};
