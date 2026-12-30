# ============================================================================
# FlyView Tests
# Tests for FlyView QML support objects
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(ProximityRadarValuesTest LABELS Integration Vehicle)
