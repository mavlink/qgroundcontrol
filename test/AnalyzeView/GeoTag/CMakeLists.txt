# ============================================================================
# GeoTag Unit Tests
# Tests for geotagging, EXIF parsing, and log parsing
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        DataFlashTestGenerator.cc
        DataFlashTestGenerator.h
        ULogTestGenerator.cc
        ULogTestGenerator.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
# EXIF test sample from https://github.com/ianare/exif-samples
qt_add_resources(
    ${CMAKE_PROJECT_NAME} "GeoTagTest_res"
    PREFIX "/unittest"
    FILES
        DSCN0010.jpg
)

add_qgc_test_suites(
    LIGHTWEIGHT
        DataFlashParserTest
        ExifParserTest
        ULogParserTest
        GeoTagControllerTest
        GeoTagDataTest
        GeoTagImageModelTest
    LABELS Unit AnalyzeView
)
