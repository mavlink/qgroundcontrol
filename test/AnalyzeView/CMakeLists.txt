# ============================================================================
# Analyze View Unit Tests
# Tests for log analysis and telemetry visualization
# ============================================================================

add_subdirectory(GeoTag)
add_subdirectory(VideoRecordings)

target_sources(
    ${_qgc_test_target}
    PRIVATE
        DataFlashTestLog.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    MAVLinkConsoleControllerTest
    LIGHTWEIGHT
        MAVLinkChartControllerTest
        MAVLinkInspectorControllerTest
    LABELS Unit AnalyzeView
)
add_qgc_test_suites(OnboardLogDownloadTest LABELS Integration AnalyzeView Vehicle)
add_qgc_test(OnboardLogFtpDownloadTest LABELS Integration AnalyzeView Vehicle)
add_qgc_test_suites(
    LIGHTWEIGHT
        MAVLinkMessageFieldTest
        MAVLinkMessageTest
        MAVLinkSystemTest
        APMDataFlashLogParserTest
        LogFileParserTest
        LogViewerControllerTest
    LABELS Unit AnalyzeView
)
add_qgc_test_suites(MavlinkLogTest LABELS Integration AnalyzeView Vehicle)
