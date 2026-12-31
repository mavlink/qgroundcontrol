# ============================================================================
# ADSB Unit Tests
# Tests for ADS-B traffic detection and collision avoidance
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    ADSBMapItemUnitsTest
    ADSBTest
    LABELS Unit
)
