# ============================================================================
# Settings Unit Tests
# Tests for application settings groups and their validation logic
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    AppSettingsTest
    FlyViewSettingsTest
    RemoteIDSettingsTest
    SettingsManagerTest
    UnitsSettingsTest
    VideoSettingsTest
    LIGHTWEIGHT
        CameraSettingsTest
        MavlinkSettingsTest
    LABELS Unit
)
add_qgc_test_suites(
    GPSCorrectionSettingsTest
    RTKSettingsTest
    LIGHTWEIGHT NTRIPSettingsTest
    LABELS Unit GPS
)
