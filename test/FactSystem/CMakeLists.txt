# ============================================================================
# Fact System Unit Tests
# Tests for parameter management and fact metadata
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        APMParameterMetaDataTest.cc
        APMParameterMetaDataTest.h
        BetaflightParameterMetaDataTest.cc
        BetaflightParameterMetaDataTest.h
        FactControlsUnitsTest.cc
        FactControlsUnitsTest.h
        FactGroupTest.cc
        FactGroupTest.h
        FactMetaDataTest.cc
        FactMetaDataTest.h
        FactPanelControllerTest.cc
        FactPanelControllerTest.h
        PX4ParameterMetaDataTest.cc
        PX4ParameterMetaDataTest.h
        FactSystemTestBase.cc
        FactSystemTestBase.h
        FactSystemTestPX4.cc
        FactSystemTestPX4.h
        FactTest.cc
        FactTest.h
        HashCheckTest.cc
        HashCheckTest.h
        LabelledFactBrowseTest.cc
        LabelledFactBrowseTest.h
        ParameterEditorControllerTest.cc
        ParameterEditorControllerTest.h
        ParameterManagerTest.cc
        ParameterManagerTest.h
        ParameterMetaDataTestHelper.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(APMParameterMetaDataTest LABELS Unit RESOURCE_LOCK TempFiles)
add_qgc_test(BetaflightParameterMetaDataTest LABELS Unit RESOURCE_LOCK TempFiles)
add_qgc_test(FactControlsUnitsTest LABELS Unit)
add_qgc_test(FactGroupTest LABELS Unit)
add_qgc_test(FactMetaDataTest LABELS Unit)
add_qgc_test(FactPanelControllerTest LABELS Integration Vehicle)
add_qgc_test(PX4ParameterMetaDataTest LABELS Unit RESOURCE_LOCK TempFiles)
add_qgc_test(FactSystemTestPX4 LABELS Integration Vehicle)
add_qgc_test(FactTest LABELS Unit)
add_qgc_test(HashCheckTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(LabelledFactBrowseTest LABELS Unit)
add_qgc_test(ParameterEditorControllerTest LABELS Integration Vehicle)
add_qgc_test(
    ParameterManagerTest
    LABELS Integration Vehicle
    TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED}
    SERIAL
    SHARDS 3
)
