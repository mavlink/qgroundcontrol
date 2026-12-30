#pragma once

#include "QmlUITestBase.h"

class MavlinkCameraControlInterface;

/// UI tests for the camera zoom in the Fly View. The camera strip has the zoom control only while the video is full
/// size, also in full screen, with the camera-reported zoom level; beside the multi-vehicle panel the strip
/// has no buttons. A tap on its buttons steps the zoom and a hold zooms continuously until released.
/// Two fingers pinching the full-size video step the zoom, while one finger is still a click or a drag there
/// and the touches on other controls stay theirs. Its full screen button toggles once per tap or double tap, and leaves
/// no virtual joystick deflected. The camera tracking button toggles tracking, also in full screen.
class FlyViewCameraZoomUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    // Each shard takes every fourth function. Keep the zoom hold, gimbal and tracking waits on separate shards.
    void _testZoomControlShowsLevelOverFullSizeVideoOnly();
    UT_PARAMETERIZED_TEST(_testZoomButtonTapStepsAndHoldZoomsContinuously);
    void _testHoldAndDragOnVideoMoveGimbal();
    void _testDoubleClickOnFullScreenButtonTogglesOnce();
    void _testCameraStripAndTilesHaveTheirCorners();
    void _testMultiVehiclePanelLeavesFullScreenButtonOverVideo();
    void _testFullScreenReleasesVirtualJoysticks();
    void _testTrackingButtonTogglesTrackingAlsoInFullScreen();
    void _testPinchOnFullSizeVideoStepsZoom();
    UT_PARAMETERIZED_TEST(_testVirtualJoystickThrottleFollowsLayout);

private:
    /// Makes MockLink's zoom camera the current camera of @p vehicle, once it has announced itself, and returns it in
    /// @p camera. Fails the test otherwise.
    void _selectZoomCamera(Vehicle* vehicle, MavlinkCameraControlInterface*& camera);
};
