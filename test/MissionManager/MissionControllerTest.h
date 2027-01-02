#pragma once

#include "MissionControllerTestBase.h"

class VisualMissionItem;

class MissionControllerTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _testLoadJsonSectionAvailable();
    void _testGlobalAltFrame();
    void _testGimbalRecalc();
    void _testVehicleYawRecalc();
    void _testMissionTimeKnownWhenReturningFromTerrainFrameSurvey();
    void _testLoiterTurnsDistance();
    void _timeFromStartIsArrivalTime();
    void _timeFromStartIncludesClimbAndSurveyDelay();
    void _gradientRangeCoversForwardFlightLegs_data();
    void _gradientRangeCoversForwardFlightLegs();
    void _gradientRangeCoversLandingApproach_data();
    void _gradientRangeCoversLandingApproach();
    void _gradientRangeNeedsTheAltitudeOfEveryLeg_data();
    void _gradientRangeNeedsTheAltitudeOfEveryLeg();
    void _gradientRangeFollowsTakeoffAltitude();
    void _testMissionReposition();
    void _testMissionOffset_data();
    void _testMissionOffset();
    void _testMissionRotate();
    void _testMissionTransformsInvalidHome();
    void _testLoadPlanRoundTripComplexItems();
    void _testInsertSurveyAppliesAltFrameInMixedMode();
    void _testInsertNonSurveyComplexItemMixedModeNoCrash();
    void _testInsertComplexItemFromKML();
    void _testLandToolInsertsSingleRtl_data();
    void _testLandToolInsertsSingleRtl();
    void _testUnitsChangeDoesNotDirtyPlan_data();
    void _testUnitsChangeDoesNotDirtyPlan();
    void _testApplyDefaultMissionAltitudeOfferedOnlyForExistingItems_data();
    void _testApplyDefaultMissionAltitudeOfferedOnlyForExistingItems();
    void _testApplyDefaultMissionAltitudeSkipsItemsInOtherFrames_data();
    void _testApplyDefaultMissionAltitudeSkipsItemsInOtherFrames();

    // Parameterized tests - runs once per autopilot type
    UT_PARAMETERIZED_TEST(_testEmptyVehicle);

private:
    void _setupVisualItemSignals(VisualMissionItem* visualItem);
};
