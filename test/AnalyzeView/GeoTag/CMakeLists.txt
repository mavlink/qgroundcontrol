# ============================================================================
# GeoTag Unit Tests
# Tests for geotagging and log parsing
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        CameraFeedbackChecks.h
        DataFlashTestGenerator.cc
        DataFlashTestGenerator.h
        ULogTestGenerator.cc
        ULogTestGenerator.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
# EXIF test sample from https://github.com/ianare/exif-samples
qt_add_resources(
    QGCUnitTests "GeoTagTest_res"
    PREFIX "/unittest"
    FILES
        DSCN0010.jpg
)

add_qgc_test_suites(
    LIGHTWEIGHT
        DataFlashParserTest
        ULogParserTest
        GeoTagControllerTest
        GeoTagDataTest
        GeoTagImageModelTest
    LABELS Unit AnalyzeView
)
