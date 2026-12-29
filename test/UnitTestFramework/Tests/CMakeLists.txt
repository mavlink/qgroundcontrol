target_sources(
    QGCUnitTests
    PRIVATE
        AllocationTrackerTest.cc
        SignalEmitter.h
        SuiteWarningProbe.cc
        SuiteWarningProbe.h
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
    LABELS Unit
)
add_qgc_test_suites(UnitTestLogExpectationTest LABELS Unit)
add_qgc_test_suites(UnitTestAsyncHelpersTest LABELS Unit Utilities)

# Add test <name>, which passes when a run of the given suites fails with output matching <regex>. The other properties are
# those of UnitTestLogExpectationTest.
function(_qgc_add_expected_suite_failure name regex)
    list(TRANSFORM ARGN PREPEND "--unittest:" OUTPUT_VARIABLE _suites)
    add_test(
        NAME ${name}
        COMMAND $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${_suites} --allow-multiple
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )
    foreach(_property IN ITEMS LABELS TIMEOUT ENVIRONMENT ENVIRONMENT_MODIFICATION)
        get_test_property(UnitTestLogExpectationTest ${_property} _value)
        if(NOT _value STREQUAL "NOTFOUND")
            set_tests_properties(${name} PROPERTIES ${_property} "${_value}")
        endif()
    endforeach()
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()

# QGC_LOG_LEVEL warns of a level it doesn't know, before the first test
_qgc_add_expected_suite_failure(UnitTestStartupWarning "FAIL!  : Startup Unexpected log messages.*QGC_LOG_LEVEL: unknown level" UnitTestLogExpectationTest)
set_property(
    TEST UnitTestStartupWarning
    APPEND
    PROPERTY ENVIRONMENT "QGC_LOG_LEVEL=unknown"
)
_qgc_add_expected_suite_failure(
    UnitTestSuiteWarning "FAIL!  : SuiteWarningProbe::cleanupTestCase\\(\\) Unexpected log messages.*from initTestCase.*from cleanupTestCase" SuiteWarningProbe
)
_qgc_add_expected_suite_failure(
    UnitTestBatchFailure "Rerun .*--unittest:SuiteWarningProbe --allow-multiple.*Start testing of UnitTestLogExpectationTest" SuiteWarningProbe UnitTestLogExpectationTest
)
