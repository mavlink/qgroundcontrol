#pragma once

#include "PlanPanelUITestBase.h"

class MissionSight;

/// UI test for the mission markers, paths, loiter circles and camera of the Plan View map. Tests are offline unless they connect a MockLink.
class PlanGeoMapUITest : public PlanPanelUITestBase
{
    Q_OBJECT

public:
    PlanGeoMapUITest() = default;

private slots:
    // Each shard takes every fourth function. Keep the two drag tables and the offscreen vehicle wait on separate shards.
    void _testGeoMapMarkerClickSelectsItem_data();
    void _testGeoMapMarkerClickSelectsItem();
    void _testGeoMapWaypointMarkerShowsMissionGimbalYaw();
    void _testGeoMapMarkerShowsWhileTerrainAltitudePending();
    void _testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor_data();
    void _testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor();
    void _testGeoMapMissionPathReturnsToPlannedHome();
    void _testGeoMapMissionPathClimbsOverHome();
    void _testGeoMapMissionPathDropsTheCurveOfADeletedSpline();
    void _testGeoMapDoesNotRecenterOnOffscreenVehicleInPlanView();
    void _testSplitIndicatorInsertsWaypointOnTheCurrentLeg_data();
    void _testSplitIndicatorInsertsWaypointOnTheCurrentLeg();
    void _testGeoMapControlsReceiveClicksOverMissionMarkers();
    void _testGeoMapDimsMissionOutsideTheMissionLayer();
    void _testGeoMapDimsLandingPatternOutsideTheMissionLayer();
    void _testGeoMapMarkerClickOutsideTheMissionLayerReachesTheMap();
    void _testGeoMapMarkerDragMovesOnlyTheCurrentItem_data();
    void _testGeoMapMarkerDragMovesOnlyTheCurrentItem();
    void _testGeoMapHomeMarkerDrag_data();
    void _testGeoMapHomeMarkerDrag();
    void _testGeoMapLandingPatternDragMovesLandingAndTurnsApproach_data();
    void _testGeoMapLandingPatternDragMovesLandingAndTurnsApproach();
    void _testGeoMapLoiterCircleEditsTheSelectedItem();
    void _testGeoMapLandingLoiterCircleEditsTheSelectedPattern();
    void _testGeoMapModeButtonTogglesCameraMode();
    void _testGeoMapCameraModeAndTiltRestoredAtStartup_data();
    void _testGeoMapCameraModeAndTiltRestoredAtStartup();
    void _testGeoMapCameraModeAndTiltSavedOnceSettled();
    void _testLineOfSightShowsWhatTheTerrainHides();
    void _testObserverPinMovesIndependentlyOfHome();
    void _testObserverPinComesIntoView();
    void _testLineOfSightPutsTheUncheckedPartFirst_data();
    void _testLineOfSightPutsTheUncheckedPartFirst();
    void _testLineOfSightButtonStaysUnderTheFinger();
    void _testLineOfSightIsForVehiclesThatFly();

private:
    void _dragMarker(bool homeMarker);
    /// Opens the Mission tab with the hill of the test terrain in view and the home position south of it
    void _openMissionTabAtHill(MissionSight*& sight);
};
