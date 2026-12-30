# ============================================================================
# FileSystem Utilities Unit Tests
# Tests for file download and filesystem operations
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LIGHTWEIGHT
        QGCFileHelperTest
        QGCFileWatcherTest
        QGCFileWriterTest
    LABELS Unit Utilities
)
add_qgc_test_suites(QGCCachedFileDownloadTest LABELS Integration Network Utilities)
add_qgc_test_suites(QGCFileDownloadTest LABELS Integration Utilities)
