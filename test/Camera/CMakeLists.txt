# ============================================================================
# Camera Unit Tests
# Tests for camera management and control
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    QGCCameraManagerTest
    VehicleCameraControlTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(LIGHTWEIGHT QGCVideoStreamInfoTest LABELS Unit Camera)
