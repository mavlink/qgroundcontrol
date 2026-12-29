target_sources(
    QGCUnitTests
    PRIVATE
        AllocationTrackerTest.cc
        SignalEmitter.h
)

# File-scope `using namespace TestFixtures;` would leak into later sources of a unity unit.
set_source_files_properties(
    TestFixturesTest.cc
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(LocalHttpTestServerTest LABELS Unit)
add_qgc_test(AllocationTrackerTest LABELS Unit)
add_qgc_test_suites(
    MultiSignalSpyTest
    TestBaseClassesTest
    TestFixturesTest
    UnitTestLogExpectationTest
    LABELS Unit
)
add_qgc_test_suites(UnitTestAsyncHelpersTest LABELS Unit Utilities)

# A warning before the first test fails the run, though the suite itself passes: QGC_LOG_LEVEL warns of a level it
# doesn't know. The other properties are those of the suite.
add_test(
    NAME UnitTestStartupWarning
    COMMAND $<TARGET_FILE:${CMAKE_PROJECT_NAME}> --unittest:UnitTestLogExpectationTest --allow-multiple
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
)
foreach(_property IN ITEMS LABELS TIMEOUT ENVIRONMENT ENVIRONMENT_MODIFICATION)
    get_test_property(UnitTestLogExpectationTest ${_property} _value)
    if(NOT _value STREQUAL "NOTFOUND")
        set_tests_properties(UnitTestStartupWarning PROPERTIES ${_property} "${_value}")
    endif()
endforeach()
set_property(
    TEST UnitTestStartupWarning
    APPEND
    PROPERTY ENVIRONMENT "QGC_LOG_LEVEL=unknown"
)
set_tests_properties(UnitTestStartupWarning PROPERTIES PASS_REGULAR_EXPRESSION "FAIL!  : Startup Unexpected log messages.*QGC_LOG_LEVEL: unknown level")
