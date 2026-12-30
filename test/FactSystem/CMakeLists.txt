# ============================================================================
# Fact System Unit Tests
# Tests for facts and their metadata
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        FactSystemTestBase.cc
        FactSystemTestBase.h
        ParameterMetaDataTestHelper.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    APMParameterMetaDataTest
    FactControlsUnitsTest
    FactMetaDataTest
    PX4ParameterMetaDataTest
    FactTest
    LabelledFactBrowseTest
    LIGHTWEIGHT
        BetaflightParameterMetaDataTest
        FactGroupTest
    LABELS Unit
)
add_qgc_test_suites(
    FactSystemTestPX4
    ParameterEditorControllerTest
    LABELS Integration Vehicle
)
