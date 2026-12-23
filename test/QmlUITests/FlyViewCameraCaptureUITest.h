#pragma once

#include "QmlUITestBase.h"

/// UI tests for the FlyView camera controls (PhotoVideoControl): a second click on the shutter button stops an interval
/// capture (issue #15064), and the title tells cameras of the same model apart.
class FlyViewCameraCaptureUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testTimelapseShutterStopsCapture();
    void _testTitleTellsCamerasOfOneModelApart();
};
