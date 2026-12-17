#pragma once

#include "BaseClasses/VehicleTest.h"

class PlanMasterController;

class PlanMasterControllerTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void _testKeptPlanFollowsCurrentVehicleHome_data();
    void _testKeptPlanFollowsCurrentVehicleHome();
    void _testInitialDownloadPreservesEdits_data();
    void _testInitialDownloadPreservesEdits();
    void _testKeptPlanRemainsUnchangedAfterSave_data();
    void _testKeptPlanRemainsUnchangedAfterSave();
    void init() final;
    void cleanup() final;

    void _testMissionPlannerFileLoad();
    void _testManualTestPlansLoad_data();
    void _testManualTestPlansLoad();
    void _testTakeoffTextFileLoad_data();
    void _testTakeoffTextFileLoad();
    void _testActiveVehicleChanged();
    void _testEmptyPlanLoadsVehicleOnce_data();
    void _testEmptyPlanLoadsVehicleOnce();
    void _initialVehicleMissionRespectsEditor_data();
    void _initialVehicleMissionRespectsEditor();
    void _vehicleSwitchKeepsPlanUntilDownload_data();
    void _vehicleSwitchKeepsPlanUntilDownload();
    void _flyViewClearKeepsPlanView();
    void _testEditsDuringBackgroundTransferAreDirty_data();
    void _testEditsDuringBackgroundTransferAreDirty();
    void _testDirtyFlagsMatrix_data();
    void _testDirtyFlagsMatrix();

    // File name property tests
    void _testFileAssociationSetOnLoad();
    void _testFileAssociationClearedOnRemoveAll();
    void _testFileAssociationClearedOnRemoveAllFromVehicle();
    void _testSaveUpdatesFileName();
    void _testFailedLoadClearsFileAssociation();
    void _testDownloadClearsFileAssociation();
    void _testBackgroundSyncPreservesFileAssociation();
    void _testUnrequestedSendCompletePreservesDirtyForUpload();
    void _testStaleInitialPlanLoadRallyCompletePreservesPlan();
    void _testShowPlanFromVehicleClearsFileAssociation();

    // showCreateFromTemplate tests — template selection mode
    void _testTemplateModeHidesTemplatesOnPlanCreatorSelection();
    void _testTemplateModeHidesTemplatesOnFileLoad();
    void _testTemplateModeRestoredOnRemoveAll();
    void _testTemplateModeRestoredOnIndividualItemRemoval();

    // showCreateFromTemplate tests — manual creation mode
    void _testManualCreationHidesTemplates();
    void _testManualCreationRestoredOnRemoveAll();
    void _testManualCreationRestoredOnIndividualItemRemoval();

    void _testPlanCreatorsFiltered();
    void _planCreatorKeepsHomePosition_data();
    void _planCreatorKeepsHomePosition();
    void _loadedSurveyRebuildsOnlyOnFenceEdit_data();
    void _loadedSurveyRebuildsOnlyOnFenceEdit();

    void _testEditMarksDirtyForSave_data();
    void _testEditMarksDirtyForSave();
    void _testRallyPointFileFrames_data();
    void _testRallyPointFileFrames();
    void _testRallyPointFramesSurviveSave();
    void _testRallyPointDefaultAltitude_data();
    void _testRallyPointDefaultAltitude();
    void _testRallyPointFramesSurviveVehicleRoundTrip();
    void _testPendingRallyTerrainBlocksSaveAndUpload();
    void _testFencePolygonTraceBlocksSaveAndUpload();

private:
    enum DirtyScenario
    {
        UploadPreservesSaveDirty,
        UploadFalseOnPlanClear,
        UploadTrueWhenSaveTrue,
        UploadTrueOnNewPlanLoad,
        SaveToFilePreservesUploadDirty,
        SaveFalseOnSuccessfulLoad,
        ClearSaveDirtyPreservesUpload,
        DownloadWithItemsNotDirtyForSave,
        DownloadEmptyNotDirtyForSave,
    };

    enum DirtyState
    {
        DirtyStateFalse,
        DirtyStateTrue,
        DirtyStateUnchanged
    };

    PlanMasterController* _masterController = nullptr;
};
