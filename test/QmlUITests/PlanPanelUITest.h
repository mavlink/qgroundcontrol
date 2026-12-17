#pragma once

#include <QtCore/QString>

#include "QmlUITestBase.h"

class CorridorScanComplexItem;
class QGeoCoordinate;
class MissionController;
class PlanMasterController;
class QQuickItem;
class StructureScanComplexItem;
class SurveyComplexItem;
class TransectStyleComplexItem;
class VisualMissionItem;

/// UI test for the tabbed Plan View panel. Tests are offline unless they connect a MockLink.
class PlanPanelUITest : public QmlUITestBase
{
    Q_OBJECT

public:
    PlanPanelUITest() = default;

private slots:
    void _testEmptyPlanStartsOnPlanTab();
    void _testLockedTabsKeepClicksFromTheMap();
    void _testTabSelectionDrivesEditingLayer();
    void _testDisabledTabsDoNotPassClicksToTheMap();
    void _testDefaultAltitudeChipOpensPlanTab();
    void _testMissionListFollowsItemsAndSelection();
    void _testItemsAddedOnPlanTabSwitchToMission();
    void _testIncompleteItemsAreFlagged();
    void _testDrillInShowsListOrInspector();
    void _testMapItemSelectionOpensClosedPanel();
    void _testPanelHeightSelectsLayout();
    void _testDividerResizesListAndInspector();
    void _testItemMenuActsOnInspectedItem();
    void _testGeoMapMarkerClickSelectsItem_data();
    void _testGeoMapMarkerClickSelectsItem();
    void _testGeoMapWaypointMarkerShowsMissionGimbalYaw();
    void _testSplitIndicatorInsertsWaypointOnTheCurrentLeg_data();
    void _testSplitIndicatorInsertsWaypointOnTheCurrentLeg();
    void _testGeoMapMarkerShowsWhileTerrainAltitudePending();
    void _testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor_data();
    void _testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor();
    void _testGeoMapMissionPathReturnsToPlannedHome();
    void _testGeoMapMissionPathClimbsOverHome();
    void _testGeoMapMissionPathDropsTheCurveOfADeletedSpline();
    void _testFenceTabAddsFenceInsideTheGeoMapViewport_data();
    void _testFenceTabAddsFenceInsideTheGeoMapViewport();
    void _testFenceTabAddsFenceInsideTheViewportOverTheDateline_data();
    void _testFenceTabAddsFenceInsideTheViewportOverTheDateline();
    void _testGeoMapDoesNotRecenterOnOffscreenVehicleInPlanView();
    void _testGeoMapControlsReceiveClicksOverMissionMarkers();
    void _testGeoMapDimsMissionOutsideTheMissionLayer();
    void _testGeoMapDimsLandingPatternOutsideTheMissionLayer();
    void _testGeoMapFenceIsEditedOnlyOnTheFenceLayer_data();
    void _testGeoMapFenceIsEditedOnlyOnTheFenceLayer();
    void _testGeoMapFencePolygonSplitHandleInsertsVertex();
    void _testGeoMapFencePolygonMenuActsOnClickedHandle_data();
    void _testGeoMapFencePolygonMenuActsOnClickedHandle();
    void _testGeoMapFencePolygonToolsReshapeThePolygon_data();
    void _testGeoMapFencePolygonToolsReshapeThePolygon();
    void _testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer_data();
    void _testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer();
    void _testGeoMapFenceClickSelectsTheFenceUnderIt_data();
    void _testGeoMapFenceClickSelectsTheFenceUnderIt();
    void _testGeoMapMarkerClickOutsideTheMissionLayerReachesTheMap();
    void _testGeoMapMarkerDragMovesOnlyTheCurrentItem_data();
    void _testGeoMapMarkerDragMovesOnlyTheCurrentItem();
    void _testGeoMapLandingPatternDragMovesLandingAndTurnsApproach_data();
    void _testGeoMapLandingPatternDragMovesLandingAndTurnsApproach();
    void _testGeoMapLoiterCircleEditsTheSelectedItem();
    void _testGeoMapLandingLoiterCircleEditsTheSelectedPattern();
    void _testGeoMapItemPolygonIsEditedOnlyWhileCurrent_data();
    void _testGeoMapItemPolygonIsEditedOnlyWhileCurrent();
    void _testGeoMapSurveyShowsAllTransectsOnlyWhileCurrent();
    void _testGeoMapSurveyTransectsFollowTheTerrainTheVehicleDoes();
    void _testGeoMapMissionPathIsNotDrawnAcrossAComplexItem();
    void _testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape_data();
    void _testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape();
    void _testGeoMapCorridorCenterlineIsEditedOnlyWhileCurrent();
    void _testGeoMapCorridorAreaIsDrawnAroundItsHoles_data();
    void _testGeoMapCorridorAreaIsDrawnAroundItsHoles();
    void _testGeoMapCorridorPolylineToolsReshapeTheCenterline_data();
    void _testGeoMapCorridorPolylineToolsReshapeTheCenterline();
    void _testGeoMapStructureScanIsDrawnAtTheAltitudesFlown_data();
    void _testGeoMapStructureScanIsDrawnAtTheAltitudesFlown();
    void _testGeoMapDimmedStructureScanIsOneOutlineFromAbove();
    void _testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent_data();
    void _testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent();
    void _testGeoMapStructureScanArrowsAreHiddenBehindTerrain();
    void _testGeoMapMissionPathMeetsTheStructureScanMarker_data();
    void _testGeoMapMissionPathMeetsTheStructureScanMarker();
    void _testGeoMapRallyMarkerClickSelectsPoint();
    void _testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint_data();
    void _testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint();
    void _testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame_data();
    void _testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame();
    void _testGeoMapRallyGroundMarkingMatchesMarkerSize_data();
    void _testGeoMapRallyGroundMarkingMatchesMarkerSize();
    void _testGeoMapModeButtonTogglesCameraMode();
    void _testGeoMapCameraModeAndTiltRestoredAtStartup_data();
    void _testGeoMapCameraModeAndTiltRestoredAtStartup();
    void _testGeoMapCameraModeAndTiltSavedOnceSettled();
    void _testVehicleClassComboChangesToolStrip_data();
    void _testVehicleClassComboChangesToolStrip();
    void _testVehicleChoiceMatchesWholePlan();
    void _testComplexItemEditorFitsInspector();
    void _testTemplateKeepsHomeAndPlacesTakeoff();
    void _testSurveyEditorShowsExclusionFenceError();
    void _testSurveyRoutedAroundExclusionFenceDrawsOnTheMap();
    void _testOpenedPlanShowsMissionTab();
    void _testOpenedPlanFitsTheFreeMapArea();
    void _testOpenedPlanDrawsSurveyRoutedAroundExclusionFence();
    void _testConnectedVehicleFixesVehicleChoiceAndEnablesVehicleActions();
    void _testVehicleConnectionKeepsPlanUntilDownload();
    void _testFenceTabAddsSelectsAndEditsFences();
    void _testBreachReturnPointOnlyForArduPilotPlanes_data();
    void _testBreachReturnPointOnlyForArduPilotPlanes();
    void _testFenceInspectorStepsAcrossEntriesInDrillIn();
    void _testRallyTabListsSelectsAndDeletesPoints();
    void _testRallyInspectorStepsInDrillIn();

private:
    /// Turns the panel flag on, boots the UI and opens the Plan view with the map at a known center.
    void _startPlanPanel();

    /// Opens the Plan view of an already booted UI and puts the map at a known center
    void _openPlanView();

    /// Sets the plan home by clicking the map while the Plan tab is active, then opens the Mission tab
    void _setHomeAndOpenMission();

    /// Home set, then a takeoff plus \a waypointCount waypoints. Leaves the Mission tab active.
    void _buildMission(int waypointCount);

    /// Map click on the Plan tab sets home, which the other tabs need
    void _setHome();

    /// Home set, then the Survey template clicked, which opens the Mission tab. \a survey is the survey of the plan it
    /// creates and \a home, when given, the home position before the template was clicked.
    void _createSurveyFromTemplate(SurveyComplexItem*& survey, QGeoCoordinate* home = nullptr);

    /// Makes \a item the current item by clicking its row on the Mission tab
    void _selectMissionItemRow(VisualMissionItem* item);

    /// Home set, then one rally point added at the map center on the GeoMap engine. \a marker is its map marker.
    void _addGeoMapRallyPoint(QQuickItem*& marker);

    /// A takeoff and a waypoint, then the complex item \a itemName, without a shape yet, as the current item on the
    /// GeoMap engine. Waits until a map item named \a visualsObjectName exists, which shows that the mission item's
    /// visuals are loaded. The Waypoint tool is left armed.
    void _addGeoMapComplexItem(const QString& itemName, VisualMissionItem*& item, const QString& visualsObjectName);

    /// _addGeoMapComplexItem for a Survey, which has no area yet
    void _addGeoMapSurvey(TransectStyleComplexItem*& survey);

    /// _addGeoMapComplexItem for a Corridor Scan, which has no centerline yet
    void _addGeoMapCorridorScan(CorridorScanComplexItem*& corridor);

    /// _addGeoMapComplexItem for a Structure Scan, which has no structure polygon yet
    void _addGeoMapStructureScan(StructureScanComplexItem*& structureScan);

    /// Gives \a structureScan a square structure polygon at the map center and waits for the flight polygon around it
    void _setSquareStructurePolygon(StructureScanComplexItem* structureScan);

    bool _selectTab(const QString& tab);
    QString _currentTab();
    int _editingLayer();
    MissionController* _missionController();
    PlanMasterController* _planMasterController();
    QString _layoutMode();
    QString _tabStyle();
    void _clickMap(qreal fractionX, qreal fractionY);
};
