#pragma once

#include "Items/CameraPanelItems.h"
#include "MockConfiguration.h"
#include "QmlComponentTest.h"

/// Tests the Fly View's camera controls without the Fly View: the capture controls (PhotoVideoControl) and the camera
/// panel. FlyViewCameraCaptureUITest and FlyViewCameraZoomUITest have what depends on the view around them.
class CameraControlsTest : public QmlVehicleTest
{
    Q_OBJECT

private slots:
    void _testTimelapseShutterStopsCapture();
    void _testTitleTellsCamerasOfOneModelApart();
    void _testCameraSettingSliderShowsCurrentValue();
    void _testCameraCommandsAskFirst();
    void _testHoldHeadingSwitchFollowsGimbal();

private:
    void _connect(MockConfiguration::Options options);
    void _showPanel();
    CameraPanelItems _panel() const { return CameraPanelItems(_rootItem); }
};
