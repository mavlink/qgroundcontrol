#pragma once

#include <memory>

#include <QtCore/QPointF>

#include "MissionControllerTestBase.h"
#include "QGroundControlQmlGlobal.h"

class MissionSight;
class SimpleMissionItem;

/// Runs MissionSight on the synthetic terrain. Its hill is half a ball, so what it hides follows from plain geometry.
class MissionSightTest : public MissionControllerTestBase
{
    Q_OBJECT

public:
    MissionSightTest();
    ~MissionSightTest() override;

private slots:
    void cleanup() override;

    void _testNothingHappensWhileOff();
    void _testObserverLeavesPlanAlone();
    void _testObserverKeepsLatestPosition();
    void _testStationaryObserverRejectsOldHome_data();
    void _testStationaryObserverRejectsOldHome();
    void _testHomeCoverage_data();
    void _testHomeCoverage();
    void _testObserverAcrossTheAntimeridian();
    void _testOfflineObstaclesAffectOnlySight_data();
    void _testOfflineObstaclesAffectOnlySight();
    void _testMissingObstacleLayerClearsResult();
    void _testNoFlightPath_data();
    void _testNoFlightPath();
    void _testHillHidesAStretch_data();
    void _testHillHidesAStretch();
    void _testHiddenPathFollowsTheMission_data();
    void _testHiddenPathFollowsTheMission();
    void _testDescentOnTheSpotCounts();
    void _testEndsOfTheStretches();
    void _testClimbBringsAllInSight();
    void _testClimbLeavesOutTheGround_data();
    void _testClimbLeavesOutTheGround();
    void _testWayToALandingPatternCountsForTheClimb();
    void _testSeriesFollowTheTerrainProfile_data();
    void _testSeriesFollowTheTerrainProfile();
    void _testItemWithoutLegsKeepsItsDistance();
    void _testShortStretchStaysInTheChart_data();
    void _testShortStretchStaysInTheChart();
    void _testSightIsDrawnOnlyOnTheAltitudeProfile();
    void _testJumpIsNotChecked_data();
    void _testJumpIsNotChecked();
    void _testBeyondTheTilesIsNotChecked();
    void _testTooLarge();
    void _testInterruptedWork_data();
    void _testInterruptedWork();
    void _testSwitchedOffWhileTerrainLoads();
    void _testLatestInputIsNext();
    void _testOldResultIsDropped();
    void _testMissingTerrainIsTakenUp();

private:
    using AltitudeFrame = QGroundControlQmlGlobal::AltitudeFrame;

    /// Starts an empty plan with home 1 km west of the hill, and a MissionSight on it that is off
    void _startPlan(MAV_AUTOPILOT firmwareType = MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE vehicleType = MAV_TYPE_QUADROTOR);
    /// Adds a waypoint at the end of the mission, null after failing the test
    SimpleMissionItem* _addWaypoint(const QGeoCoordinate& coordinate, double altitude, AltitudeFrame frame = AltitudeFrame::AltitudeFrameRelative);
    /// Adds a leg from south to north, 1 km east of the hill, that the hill hides from home in the middle
    void _addLegBehindTheHill(double altitude, double length = 3000);
    /// Waits for the result of the last change of the mission: the climb needed to within 2 m
    void _waitForClimb(double climbNeeded);
    /// Compares the series of the mission with those of a TerrainProfile
    /// @param allIsKnown whether every altitude is known in the end
    void _compareWithTheTerrainProfile(bool allIsKnown);

    std::unique_ptr<MissionSight> _sight;
};
