#pragma once

#include "UnitTest.h"

class VideoSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDecoderSettingsShownWithBackendThatTakesThem();
    void _videoFitEnumMatchesMetaData();
    void _retiredVideoFitsShowWholePicture();
    void _forcedAspectRatioLabelsAreTheirRatios();
    void _videoSourcesFollowCameras();
    UT_PARAMETERIZED_TEST(_absentStoredCameraStaysSelected);
    void _cameraFormatsFollowCamera();
    void _recordingCodecsAreThoseQtEncodes();
    void _overriddenVideoSourcesAreKept();
};
