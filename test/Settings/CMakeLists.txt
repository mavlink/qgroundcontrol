# ============================================================================
# Settings Unit Tests
# Tests for application settings groups and their validation logic
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    AppSettingsTest
    CameraSettingsTest
    FlyViewSettingsTest
    MavlinkSettingsTest
    RemoteIDSettingsTest
    SettingsManagerTest
    UnitsSettingsTest
    VideoSettingsTest
    LABELS Unit
)
add_qgc_test_suites(
    GPSCorrectionSettingsTest
    NTRIPSettingsTest
    RTKSettingsTest
    LABELS Unit GPS
)
