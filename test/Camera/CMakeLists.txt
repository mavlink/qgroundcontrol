# ============================================================================
# Camera Unit Tests
# Tests for camera management and control
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_sources(
    ${_qgc_test_target}
    PRIVATE
        CameraTestHelpers.h
)

add_qgc_test_suites(
    CameraControlsTest
    QGCCameraManagerTest
    VehicleCameraControlTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(LIGHTWEIGHT QGCVideoStreamInfoTest LABELS Unit Camera)
