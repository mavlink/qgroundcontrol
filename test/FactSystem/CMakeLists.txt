# ============================================================================
# Fact System Unit Tests
# Tests for parameter management and fact metadata
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        FactSystemTestBase.cc
        FactSystemTestBase.h
        ParameterManagerTest.cc
        ParameterManagerTest.h
        ParameterMetaDataTestHelper.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    APMParameterMetaDataTest
    BetaflightParameterMetaDataTest
    FactControlsUnitsTest
    FactGroupTest
    FactMetaDataTest
    PX4ParameterMetaDataTest
    FactTest
    LabelledFactBrowseTest
    LABELS Unit
)
add_qgc_test_suites(
    FactPanelControllerTest
    FactSystemTestPX4
    ParameterEditorControllerTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(HashCheckTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(
    ParameterManagerTest
    LABELS Integration Vehicle
    TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED}
    SERIAL
    SHARDS 3
)
