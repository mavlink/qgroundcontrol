# ============================================================================
# Follow Me Unit Tests
# Tests for Follow Me mode and vehicle tracking
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(FollowMeTest LABELS Integration Vehicle)
