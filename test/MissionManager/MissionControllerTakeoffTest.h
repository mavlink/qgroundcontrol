#pragma once

#include "MissionControllerTestBase.h"

class MissionControllerTakeoffTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _testVTOLTakeoffModes_data();
    void _testVTOLTakeoffModes();
    void _testArduPilotVTOLOrdinaryTakeoffCompatibility();
    void _testUnsupportedVTOLMulticopterTakeoff();
    void _testVTOLMulticopterTakeoffAfterFixedWingTransition();
    void _testVTOLTakeoffJsonRoundTrip_data();
    void _testVTOLTakeoffJsonRoundTrip();
    void _testAltitudeOnlyTakeoffFromVehicleStandsOnHome();
    void _testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch_data();
    void _testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch();
};
