# ============================================================================
# Component Information Unit Tests
# Tests for vehicle component metadata caching and translation
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    QGCUnitTests "VehicleTest_ComponentInformation_res"
    PREFIX "/unittest"
    FILES
        TranslationTest.json
        TranslationTest_de_DE.ts
        actuators.example.json
)

add_qgc_test_suites(
    ComponentInformationManagerTest
    RequestMetaDataTypeStateMachineTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(
    LIGHTWEIGHT
        ComponentInformationCacheTest
        ComponentInformationTranslationTest
        JsonSchemaValidatorTest
    LABELS Unit Vehicle
)
