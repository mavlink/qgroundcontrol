# ============================================================================
# Video QML Module
# Video components shared by the Fly View, the toolbar and the camera controls.
# ============================================================================

qt_add_library(VideoManagerModule STATIC)

qt_add_qml_module(
    VideoManagerModule
    URI QGroundControl.VideoManager
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        CameraPinchZoom.qml
        NoVideoPlaceholder.qml
        OnScreenCameraTrackingController.qml
        PressHoldRing.qml
        TelemetryOverlayText.qml
        ThermalVideoOverlay.qml
        UVCControlSlider.qml
        VideoDisplaySettingsGroup.qml
        VideoFullScreenButton.qml
        VideoGridLines.qml
        VideoHealth.qml
        VideoLossLabel.qml
        VideoSourceStats.qml
        VideoStatusLabel.qml
        VideoStreamFormat.js
        VideoStreamOutput.qml
        VideoStreamStatsGroup.qml
        VideoTile.qml
        VideoTiles.qml
        VideoView.qml
    NO_PLUGIN
)
