# ============================================================================
# Sensor Unit Tests
# Tests for the sensors of the device QGC runs on
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(QGCCompassTest LABELS Unit Utilities)
