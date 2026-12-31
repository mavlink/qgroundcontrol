# ============================================================================
# EXIF Utilities Unit Tests
# Tests for ExifParser and ExifUtility (metadata reading/writing using libexif)
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Note: Test image DSCN0010.jpg is provided by test/AnalyzeView resources

add_qgc_test_suites(
    LIGHTWEIGHT
        ExifParserTest
        ExifUtilityTest
    LABELS Unit Utilities
)
