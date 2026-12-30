#pragma once

#include "Items/CameraPanelItems.h"
#include "QmlUITestBase.h"

/// UI tests for the camera strip in the Fly View; CameraControlsTest has those of the camera controls and panel that don't
/// need the view. The camera's free storage and battery show in the strip above the controls, not in the controls as well,
/// with the exposure settings that apply.
/// Clicking the strip opens the camera panel at its Camera tab, which the controls then have no
/// button for; its gear keeps it there for a camera with nothing else to show. A strip too wide for the window leaves out
/// the exposure settings, and one still too wide goes under the tool strip.
class FlyViewCameraCaptureUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testCameraStripShowsCameraStatusAndOpensSettings();
    void _testCameraStripOpensSettingsOfCameraWithNothingToShow();
    void _testCameraPanelOpensAtTabOfWhatWasClicked();
    void _testRefusedGimbalCommandOffersToRequestControl();
    void _testCameraStripShowsExposureSettingsThatApply();

private:
    CameraPanelItems _panel() const { return CameraPanelItems(_rootItem); }
};
