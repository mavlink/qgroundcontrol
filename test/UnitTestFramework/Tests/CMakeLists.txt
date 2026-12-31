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

add_qgc_test_suites(LIGHTWEIGHT LocalHttpTestServerTest LABELS Unit)
add_qgc_test(AllocationTrackerTest LIGHTWEIGHT LABELS Unit)
add_qgc_test_suites(
    QmlItemsTest
    TestBaseClassesTest
    TestFixturesTest
    LIGHTWEIGHT MultiSignalSpyTest
    LABELS Unit
)
add_qgc_test_suites(LIGHTWEIGHT UnitTestLogExpectationTest LABELS Unit)
add_qgc_test_suites(LIGHTWEIGHT UnitTestAsyncHelpersTest LABELS Unit Utilities)

# Run harness checks in the same environment as the lightweight suites.
function(_qgc_add_runner_test name)
    add_test(
        NAME ${name}
        COMMAND ${ARGN}
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )
    foreach(_property IN ITEMS LABELS TIMEOUT ENVIRONMENT ENVIRONMENT_MODIFICATION)
        get_test_property(UnitTestLogExpectationTest ${_property} _value)
        if(NOT _value STREQUAL "NOTFOUND")
            set_tests_properties(${name} PROPERTIES ${_property} "${_value}")
        endif()
    endforeach()
endfunction()

# Check the output of a run of the given suites, functions or data rows.
function(_qgc_add_runner_output_test name regex)
    list(TRANSFORM ARGN PREPEND "--unittest:" OUTPUT_VARIABLE _suites)
    _qgc_add_runner_test(${name} $<TARGET_FILE:QGCUnitTests> ${_suites} --allow-multiple)
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()

_qgc_add_runner_test(UnitTestTimings "${CMAKE_COMMAND}" "-DTEST_EXE=$<TARGET_FILE:QGCUnitTests>" -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckRunnerTimings.cmake")

# QGC_LOG_LEVEL warns of a level it doesn't know, before the first test
_qgc_add_runner_output_test(UnitTestStartupWarning "FAIL!  : Startup Unexpected log messages.*QGC_LOG_LEVEL: unknown level" UnitTestLogExpectationTest)
set_property(
    TEST UnitTestStartupWarning
    APPEND
    PROPERTY ENVIRONMENT "QGC_LOG_LEVEL=unknown"
)
_qgc_add_runner_output_test(
    UnitTestSuiteWarning "FAIL!  : SuiteWarningProbe::cleanupTestCase\\(\\) Unexpected log messages.*from initTestCase.*from cleanupTestCase" SuiteWarningProbe
)
_qgc_add_runner_output_test(
    UnitTestBatchFailure "Rerun .*--unittest:SuiteWarningProbe --allow-multiple.*Start testing of UnitTestLogExpectationTest" SuiteWarningProbe UnitTestLogExpectationTest
)
set_property(
    TEST UnitTestBatchFailure
    APPEND
    PROPERTY ENVIRONMENT "QGC_TEST_ORDER="
)
_qgc_add_runner_output_test(UnitTestSettingsLeak "Settings still changed after restoration: .*audioMuted" SettingsLeakProbe)
_qgc_add_runner_output_test(
    UnitTestReverseOrder "Rerun .*--unittest:UnitTestLogExpectationTest --unittest:SuiteWarningProbe --allow-multiple" SuiteWarningProbe UnitTestLogExpectationTest
)
set_property(
    TEST UnitTestReverseOrder
    APPEND
    PROPERTY ENVIRONMENT "QGC_TEST_ORDER=reverse"
)
# Two rows and a function without rows, beside initTestCase() and cleanupTestCase()
set(_function QGCCommandLineParserTest::_testParseUnitTestShard)
_qgc_add_runner_output_test(UnitTestFunctionSelection "Totals: 5 passed, 0 failed" "${_function}:zero-index" QGCCommandLineParserTest::_testDefaultResult "${_function}:last")
_qgc_add_runner_output_test(UnitTestUnknownRow "Unknown testdata for function _testParseUnitTestShard.*Totals: [0-9]+ passed, 1 failed" "${_function}:unknown")
