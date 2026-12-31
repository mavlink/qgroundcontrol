#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class MavlinkCameraControlInterface;

class VehicleCameraControlTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _testCameraCapFlags();
    void _testTimeLapseIgnoredWithoutImageCapture();
    void _testPhotoCaptureModeSharedByCameras();
    void _testVideoRecording_data();
    void _testVideoRecording();
    void _testLocalVideoRecording();
    UT_PARAMETERIZED_TEST(_testRecordTimeShowsHoursOnlyWhenNeeded);
    void _testZoomTriggersCameraSettingsRequest();
    void _testZoomCommandNotDroppedWhilePreviousPending();
    void _testExtraStreamsStartAndStop();
    void _testFieldOfView();
    void _testTrackingState();
    void _testThermalStreamIsOneToSelect_data();
    void _testThermalStreamIsOneToSelect();
    void _testSelectableStreams();
    void _testStreamAnnouncedAnewIsUpdated();
    void _testNameFieldReadIsBounded();
    void _testCameraNamesCannotSteerCachePath();
    void _testOrdinaryCameraNamesUnchanged();
    void _testDistinctCameraNamesDoNotShareCacheFile();
    void _testConstructorBuildsCacheFileFromBoundedNames();
    void _testFtpDefinitionDownloadRefusedFallsBack();
    UT_PARAMETERIZED_TEST(_testFtpDefinitionDownloadIsSavedAsCacheFile);
    void _testGzipFtpDefinitionIsCached();
    UT_PARAMETERIZED_TEST(_testUnusableFtpDefinitionDoesNotStallSetup);
    void _testOfflineDefinitionIsNotCached();

private:
    void _connectVehicle(MockConfiguration* mockConfig);
    /// The mock vehicle's first camera (MAV_COMP_ID_CAMERA), once both of its cameras are discovered; null if they
    /// aren't in time.
    MavlinkCameraControlInterface* _firstCamera();
};
