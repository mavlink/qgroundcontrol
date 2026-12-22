find_package(Qt6 REQUIRED COMPONENTS Test)
include(TestSupport)

add_custom_target(portable-tests COMMENT "Build the portable utility test executables")

# The harness of every portable test: the part of the application's harness that needs no application, its own
# capture of the log, and the fixtures that need no application
set(_qgc_test_framework_dir ${PROJECT_SOURCE_DIR}/test/UnitTestFramework)
add_library(
    QGCPortableTestHarness STATIC
    PortableTest.cc
    PortableTest.h
    ${_qgc_test_framework_dir}/TestTimeout.h
    ${_qgc_test_framework_dir}/UnitTestBase.cc
    ${_qgc_test_framework_dir}/UnitTestBase.h
    ${_qgc_test_framework_dir}/Fixtures/FileFixtures.cc
    ${_qgc_test_framework_dir}/Fixtures/FileFixtures.h
    ${_qgc_test_framework_dir}/Fixtures/ProcessFixtures.cc
    ${_qgc_test_framework_dir}/Fixtures/ProcessFixtures.h
)
set_target_properties(
    QGCPortableTestHarness
    PROPERTIES
        AUTOMOC ON
)
target_compile_definitions(
    QGCPortableTestHarness
    PUBLIC
        QGC_PORTABLE_TEST
        QGC_UNITTEST_BUILD
)
target_include_directories(
    QGCPortableTestHarness
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${_qgc_test_framework_dir}
        ${_qgc_test_framework_dir}/Fixtures
)
target_link_libraries(
    QGCPortableTestHarness
    PUBLIC Qt6::Test
    PRIVATE QGCLoggingCategory
)

# Build a test executable on the portable harness
function(qgc_add_portable_test_executable name source)
    add_executable(${name} ${source}.cc ${source}.h)
    set_target_properties(
        ${name}
        PROPERTIES
            AUTOMOC ON
            MACOSX_BUNDLE OFF
            WIN32_EXECUTABLE OFF
    )
    target_include_directories(${name} PRIVATE ${PROJECT_BINARY_DIR})
    target_link_libraries(${name} PRIVATE QGCPortableTestHarness)
    add_dependencies(portable-tests ${name})
endfunction()

# Give a portable test its labels, its timeout and, like the tests of the application, a temporary directory of its own
function(qgc_set_portable_test_properties test)
    set(_tmpdir "${CMAKE_BINARY_DIR}/test-tmp/${test}")
    file(MAKE_DIRECTORY "${_tmpdir}")
    set(_environment "QT_FATAL_CRITICALS=1" "TMPDIR=${_tmpdir}")
    if(WIN32)
        list(APPEND _environment "TMP=${_tmpdir}" "TEMP=${_tmpdir}")
    endif()
    set_tests_properties(
        ${test}
        PROPERTIES
            LABELS "Unit;Portable"
            TIMEOUT 60
            ENVIRONMENT "${_environment}"
    )
endfunction()

# Register an executable that shares its test body with the application harness
function(qgc_add_portable_test name source)
    qgc_add_portable_test_executable(${name} ${source})
    add_test(NAME Portable.${name} COMMAND ${name})
    qgc_set_portable_test_properties(Portable.${name})
endfunction()

# The harness itself: that it fails a test function that misbehaves. Each function of the probe is a test of its own.
# One that fails on purpose passes on the failure it is to cause, whatever the exit code: <function>|<failure>
qgc_add_portable_test_executable(PortableHarnessProbe PortableHarnessProbe)
set(_qgc_harness_probe_cases
    "unexpectedWarning|Unexpected log messages \\(strict mode\\).*Failure context dump for .PortableHarnessProbe"
    "unverifiedExpectation|expectLogMessage was called without a matching verifyExpectedLogMessage"
    "expectationWithoutMessage|Expected log message was not captured after expectLogMessage" "debugAndInfoAreOff|" "warningFromAnotherThread|"
)
foreach(_qgc_harness_probe_case IN LISTS _qgc_harness_probe_cases)
    string(REGEX MATCH "^([^|]+)\\|(.*)$" _qgc_harness_probe_match "${_qgc_harness_probe_case}")
    set(_qgc_harness_probe_test "Portable.PortableHarnessProbe.${CMAKE_MATCH_1}")
    add_test(NAME ${_qgc_harness_probe_test} COMMAND PortableHarnessProbe "_${CMAKE_MATCH_1}")
    qgc_set_portable_test_properties(${_qgc_harness_probe_test})
    if(CMAKE_MATCH_2)
        set_tests_properties(${_qgc_harness_probe_test} PROPERTIES PASS_REGULAR_EXPRESSION "FAIL! +: PortableHarnessProbe::_${CMAKE_MATCH_1}\\(\\) ${CMAKE_MATCH_2}")
    endif()
endforeach()

qgc_add_portable_test(DataRateTrackerTest ../Utilities/DataRateTrackerTest)
target_link_libraries(DataRateTrackerTest PRIVATE QGCIO)

qgc_add_portable_test(QGCCommandLineParserTest ../Utilities/QGCCommandLineParserTest)
target_sources(
    QGCCommandLineParserTest
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src/Utilities/QGCCommandLineParser.cc
)
target_include_directories(QGCCommandLineParserTest PRIVATE ${PROJECT_SOURCE_DIR}/src/Utilities)
target_link_libraries(QGCCommandLineParserTest PRIVATE QGCLoggingCategory)

qgc_add_portable_test(QGCMathTest ../Utilities/QGCMathTest)
target_link_libraries(QGCMathTest PRIVATE QGCMath)

qgc_add_portable_test(ChecksumsTest ../Utilities/Math/ChecksumsTest)
target_link_libraries(ChecksumsTest PRIVATE QGCChecksums)

qgc_add_portable_test(WireFieldsTest ../Utilities/Parsing/Wire/WireFieldsTest)
target_link_libraries(WireFieldsTest PRIVATE QGCWire)

qgc_add_portable_test(ExponentialBackoffTest ../Utilities/Timing/ExponentialBackoffTest)
target_link_libraries(ExponentialBackoffTest PRIVATE QGCTiming)

qgc_add_portable_test(MonotonicClockTest ../Utilities/Timing/MonotonicClockTest)
target_link_libraries(MonotonicClockTest PRIVATE QGCClock)

qgc_add_portable_test(SecureMemoryTest ../Utilities/SecureMemoryTest)
target_include_directories(SecureMemoryTest PRIVATE ${PROJECT_SOURCE_DIR}/src/Utilities/Memory)

qgc_add_portable_test(JsonHelperTest ../Utilities/Parsing/Json/JsonHelperTest)
target_link_libraries(JsonHelperTest PRIVATE QGCParsing)

qgc_add_portable_test(GeoTest ../Utilities/Geo/GeoTest)
target_link_libraries(GeoTest PRIVATE QGCGeoMath)
qgc_add_benchmark_support(GeoTest)
qgc_add_property_support(GeoTest)
