#pragma once

#include "UnitTest.h"

class MavlinkCameraControlInterface;
class MockConfiguration;
class MockLink;
class Vehicle;

class VehicleCameraControlTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void init() override;
    void cleanup() override;

    void _testCameraCapFlags();
    void _testTimeLapseIgnoredWithoutImageCapture();
    void _testPhotoCaptureModeSharedByCameras();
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

    MockLink* _mockLink = nullptr;
    Vehicle* _vehicle = nullptr;
};
