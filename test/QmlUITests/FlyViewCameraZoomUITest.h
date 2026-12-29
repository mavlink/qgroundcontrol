#pragma once

#include "QmlUITestBase.h"

class MavlinkCameraControlInterface;

/// UI tests for the camera controls and full screen in the Fly View. The tab on the tool strip hides everything but the
/// main view and the tabs, once per click or double-click, and leaves no virtual joystick deflected. The tab on the
/// photo/video controls hides these and the camera strip.
/// The strip has the camera-reported zoom level only while the video is full size; beside the multi-vehicle panel it has
/// neither that nor buttons. Two fingers pinching the full-size video, or the mouse wheel over it, step the zoom, while
/// one finger is still a click or a drag there and the touches on other controls stay theirs. The camera tracking button
/// toggles tracking, also in full screen. The compass strip is over the video alone, clear of the widgets.
class FlyViewCameraZoomUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    // Each shard takes every fourth function. Keep the gimbal, tracking and pinch waits on separate shards.
    void _testZoomLevelShownOverFullSizeVideoOnly();
    void _testCameraControlsTabHidesControlsAndStrip();
    void _testCompassStripShownOverVideoClearOfWidgets();
    void _testHoldAndDragOnVideoMoveGimbal();
    void _testToolStripTabHidesEverything();
    void _testCameraStripAndTilesHaveTheirCorners();
    void _testMultiVehiclePanelLeavesVideoInCameraStrip();
    void _testFullScreenReleasesVirtualJoysticks();
    void _testTrackingButtonTogglesTrackingAlsoInFullScreen();
    void _testPinchAndWheelOnFullSizeVideoStepZoom();
    UT_PARAMETERIZED_TEST(_testVirtualJoystickThrottleFollowsLayout);

private:
    /// Makes MockLink's zoom camera the current camera of @p vehicle, once it has announced itself, and returns it in
    /// @p camera. Fails the test otherwise.
    void _selectZoomCamera(Vehicle* vehicle, MavlinkCameraControlInterface*& camera);

    /// Clicks the tab that hides and shows the camera controls, and waits until it can be clicked again.
    void _clickCameraControlsTab();
};
