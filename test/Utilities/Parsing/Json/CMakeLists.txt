# ============================================================================
# JSON Parsing Utility Unit Tests
# Tests for JsonParsing validation and file parsing helpers
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    JsonHelperTest
    JsonParsingTest
    JsonResourceAuditTest
    LABELS Unit Utilities
)
