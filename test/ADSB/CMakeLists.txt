# ============================================================================
# ADSB Unit Tests
# Tests for ADS-B traffic detection and collision avoidance
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# TODO: Enable ADSB simulator test resources
# qt_add_resources(${CMAKE_PROJECT_NAME} "ADSBTest_res"
#     PREFIX "/unittest"
#     FILES
#         ADSB_Simulator.py
# )

add_qgc_test_suites(
    ADSBMapItemUnitsTest
    ADSBTest
    LABELS Unit
)
