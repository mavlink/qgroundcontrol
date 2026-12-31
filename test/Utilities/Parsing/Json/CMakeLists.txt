# ============================================================================
# JSON Parsing Utility Unit Tests
# Tests for JsonParsing validation and file parsing helpers
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    JsonResourceAuditTest
    LIGHTWEIGHT
        JsonHelperTest
        JsonParsingTest
    LABELS Unit Utilities
)
