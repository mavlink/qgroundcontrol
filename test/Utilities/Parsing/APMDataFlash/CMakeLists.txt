# ============================================================================
# DataFlash Utility Unit Tests
# Tests for DataFlashUtility (general-purpose DataFlash parsing)
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(LIGHTWEIGHT APMDataFlashUtilityTest LABELS Unit Utilities)
