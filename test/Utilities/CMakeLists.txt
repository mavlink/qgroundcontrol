# ============================================================================
# Utilities Unit Tests
# Tests for various utility modules
# ============================================================================

add_subdirectory(Audio)
add_subdirectory(Compression)
add_subdirectory(Concurrency)
add_subdirectory(Database)
add_subdirectory(FileSystem)
add_subdirectory(Geo)
add_subdirectory(Logging)
add_subdirectory(Math)
add_subdirectory(Network)
add_subdirectory(ObjectModels)
add_subdirectory(Parsing)
add_subdirectory(Platform)
add_subdirectory(Sensors)
add_subdirectory(StateMachine)
add_subdirectory(Timing)
add_subdirectory(Standalone)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    ${CMAKE_PROJECT_NAME} "UtilitiesTest_res"
    PREFIX "/unittest"
    FILES
        arducopter.apj
)

add_qgc_test_suites(
    LIGHTWEIGHT
        DataRateTrackerTest
        QGCCommandLineParserTest
        QGCMathTest
        QGCVersionCheckTest
        SecureMemoryTest
    LABELS Unit Utilities
)
