# ============================================================================
# Camera Unit Tests
# Tests for camera management and control
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_sources(
    QGCUnitTests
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
