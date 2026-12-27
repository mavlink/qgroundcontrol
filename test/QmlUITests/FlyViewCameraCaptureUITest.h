#pragma once

#include "QmlUITestBase.h"

/// UI tests for the FlyView camera controls (PhotoVideoControl): a second click on the shutter button stops an interval
/// capture (issue #15064), and the title tells cameras of the same model apart. The camera's free storage and battery
/// show in the camera strip above the controls, not in the controls as well, with the exposure settings that apply.
/// Clicking the strip opens the camera panel at its Camera tab, which the controls then have no
/// button for; its gear keeps it there for a camera with nothing else to show. A strip too wide for the window leaves out
/// the exposure settings, and one still too wide goes under the tool strip.
class FlyViewCameraCaptureUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testTimelapseShutterStopsCapture();
    void _testTitleTellsCamerasOfOneModelApart();
    void _testCameraStripShowsCameraStatusAndOpensSettings();
    void _testCameraStripOpensSettingsOfCameraWithNothingToShow();
    void _testCameraPanelOpensAtTabOfWhatWasClicked();
    void _testRefusedGimbalCommandOffersToRequestControl();
    void _testCameraStripShowsExposureSettingsThatApply();
};
