#pragma once

#include <QtCore/QString>

#include "PlanPanelUITestBase.h"

/// UI test for the tabs, list and inspector of the Plan View panel, and the vehicle a plan is made for. Tests are offline unless they connect a MockLink.
class PlanPanelUITest : public PlanPanelUITestBase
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
    void _testVehicleClassComboChangesToolStrip_data();
    void _testVehicleClassComboChangesToolStrip();
    void _testVehicleChoiceMatchesWholePlan();
    void _testWaypointSettingsFollowFirmware_data();
    void _testWaypointSettingsFollowFirmware();
    void _testLandingSettingsFollowFirmware_data();
    void _testLandingSettingsFollowFirmware();
    void _testComplexItemEditorFitsInspector();
    void _testOpenedPlanShowsMissionTab();
    void _testOpenedPlanFitsTheFreeMapArea();
    void _testConnectedVehicleFixesVehicleChoiceAndEnablesVehicleActions();
    void _testVehicleConnectionKeepsPlanUntilDownload();

private:
    int _editingLayer();
    QString _layoutMode();
    QString _tabStyle();
};
