# ============================================================================
# QGroundControl Test Infrastructure
# ============================================================================
# CTest integration with labels, timeouts, and resource locking.
#
# Usage:
#   include(QGCTest)
#   add_qgc_test(MyTest LABELS Unit)
#   add_qgc_test(MyIntegrationTest LABELS Integration RESOURCE_LOCK MockLink)

include_guard(GLOBAL)

if(NOT QGC_BUILD_TESTING)
    return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/Helpers.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/modules/CacheDefault.cmake")

# ----------------------------------------------------------------------------
# Configuration
# ----------------------------------------------------------------------------

cmake_host_system_information(RESULT _num_cores QUERY NUMBER_OF_LOGICAL_CORES)
if(NOT _num_cores MATCHES "^[1-9][0-9]*$")
    set(_num_cores 1)
endif()
math(EXPR _num_slots "2 * ${_num_cores}")
set(QGC_TEST_PARALLEL_LEVEL
    ${_num_slots}
    CACHE STRING "CTest slots of the check targets; see PROCESSORS of add_qgc_test()"
)

qgc_set_cache_default(QGC_TEST_TIMEOUT_UNIT 120 "Timeout for unit tests (seconds)" PREVIOUS 60)
set(QGC_TEST_TIMEOUT_INTEGRATION
    120
    CACHE STRING "Timeout for integration tests (seconds)"
)
set(QGC_TEST_TIMEOUT_SLOW
    180
    CACHE STRING "Timeout for slow tests (seconds)"
)
qgc_set_cache_default(QGC_TEST_TIMEOUT_DEFAULT 120 "Default test timeout (seconds)" PREVIOUS 90)

option(QGC_TEST_ONSCREEN "Run tests with native display instead of offscreen" OFF)
set(QGC_TEST_BATCH_SIZE
    1
    CACHE STRING "Maximum lightweight suites per CTest process (1 runs each separately)"
)

# LSan's tracer process needs ptrace, which Yama (ptrace_scope>=1) and containers
# often block, failing tests with "Tracer caught signal 11" at exit. Tests therefore
# run with detect_leaks=0 unless this is ON, as in the Linux-sanitizers preset.
option(QGC_TEST_DETECT_LEAKS "Allow LSan leak detection under ASan (requires ptrace permission)" OFF)

foreach(_qgc_positive_setting IN ITEMS QGC_TEST_PARALLEL_LEVEL QGC_TEST_BATCH_SIZE)
    if(NOT "${${_qgc_positive_setting}}" MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "${_qgc_positive_setting} must be a positive integer")
    endif()
endforeach()

foreach(_qgc_timeout_setting IN ITEMS QGC_TEST_TIMEOUT_UNIT QGC_TEST_TIMEOUT_INTEGRATION QGC_TEST_TIMEOUT_SLOW QGC_TEST_TIMEOUT_DEFAULT)
    if(NOT "${${_qgc_timeout_setting}}" MATCHES "^[0-9]+$")
        message(FATAL_ERROR "${_qgc_timeout_setting} must be a non-negative integer")
    endif()
endforeach()

# ----------------------------------------------------------------------------
# Convenience Targets
# ----------------------------------------------------------------------------

add_custom_target(
    check
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" --no-tests=error --output-on-failure --parallel ${QGC_TEST_PARALLEL_LEVEL}
    USES_TERMINAL
    COMMENT "Running all tests"
    VERBATIM
)

add_custom_target(
    check-unit
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -L Unit --no-tests=error --output-on-failure --parallel ${QGC_TEST_PARALLEL_LEVEL}
    USES_TERMINAL
    COMMENT "Running unit tests"
    VERBATIM
)

add_custom_target(
    check-integration
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -L Integration --no-tests=error --output-on-failure --parallel 1
    USES_TERMINAL
    COMMENT "Running integration tests"
    VERBATIM
)

add_custom_target(
    check-fast
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -LE Slow --no-tests=error --output-on-failure --parallel ${QGC_TEST_PARALLEL_LEVEL}
    USES_TERMINAL
    COMMENT "Running fast tests (excluding Slow)"
    VERBATIM
)

add_custom_target(
    check-ci
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -LE "Flaky|Network" --no-tests=error --output-on-failure --parallel ${QGC_TEST_PARALLEL_LEVEL}
    USES_TERMINAL
    COMMENT "Running CI-safe tests"
    VERBATIM
)

set(QGC_TEST_FLAKY_REPEAT
    3
    CACHE STRING "Repeat count for the check-flaky target"
)
if(NOT QGC_TEST_FLAKY_REPEAT MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "QGC_TEST_FLAKY_REPEAT must be a positive integer")
endif()
add_custom_target(
    check-flaky
    COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -LE "Network" --repeat until-fail:${QGC_TEST_FLAKY_REPEAT} --no-tests=error --output-on-failure --parallel
            ${QGC_TEST_PARALLEL_LEVEL}
    USES_TERMINAL
    COMMENT "Running tests ${QGC_TEST_FLAKY_REPEAT}x (until-fail) to surface flaky failures"
    VERBATIM
)

# Category-specific targets
set(_qgc_test_categories MissionManager Vehicle Utilities MAVLink Comms)
foreach(_category IN LISTS _qgc_test_categories)
    string(TOLOWER ${_category} _target_suffix)
    add_custom_target(
        check-${_target_suffix}
        COMMAND "${CMAKE_CTEST_COMMAND}" --build-config "$<CONFIG>" -L ${_category} --no-tests=error --output-on-failure --parallel ${QGC_TEST_PARALLEL_LEVEL}
        USES_TERMINAL
        COMMENT "Running ${_category} tests"
        VERBATIM
    )
endforeach()

# Collect all check targets for build dependency injection
set(_qgc_check_targets check check-unit check-integration check-fast check-ci check-flaky)
foreach(_category IN LISTS _qgc_test_categories)
    string(TOLOWER ${_category} _target_suffix)
    list(APPEND _qgc_check_targets check-${_target_suffix})
endforeach()

# Ensure all check targets build the test program first
foreach(_target IN LISTS _qgc_check_targets)
    add_dependencies(${_target} QGCUnitTests)
endforeach()

# Call after registering the suites. Ninja's previous AUTOMOC depfile cannot name a newly added
# test in a subdirectory. Give it one known input that changes only when the source set changes.
function(qgc_track_test_moc_sources target)
    if(NOT CMAKE_GENERATOR MATCHES "^Ninja")
        return()
    endif()
    get_target_property(_sources ${target} SOURCES)
    list(SORT _sources)
    string(SHA256 _digest "${_sources}")
    set(_header "${CMAKE_CURRENT_BINARY_DIR}/${target}MocSources.h")
    _qgc_write_if_changed("${_header}" "// Test source set ${_digest}\n")
    target_sources(
        ${target}
        PRIVATE
            "${_header}"
    )
endfunction()

# Call after registering the suites. Tells the test runner the labels that add_qgc_test() was given, and which suites
# are lightweight.
function(qgc_generate_test_labels target)
    get_property(_entries GLOBAL PROPERTY QGC_TEST_LABEL_ENTRIES)
    get_property(_lightweight GLOBAL PROPERTY QGC_TEST_LIGHTWEIGHT_ENTRIES)
    configure_file("${CMAKE_SOURCE_DIR}/test/UnitTestFramework/UnitTestLabels.cc.in" "${CMAKE_CURRENT_BINARY_DIR}/UnitTestLabels.cc" @ONLY)
    target_sources(
        ${target}
        PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/UnitTestLabels.cc"
    )
endfunction()

# ----------------------------------------------------------------------------
# Valgrind Tests
# ----------------------------------------------------------------------------

# Adds a registered test, run as the remaining arguments, to the list of the check-memcheck targets. They have a list of
# their own because a test's TIMEOUT overrides `ctest --timeout`, and Valgrind needs several times as long.
function(_qgc_add_memcheck_test name timeout)
    if(NOT VALGRIND_EXECUTABLE)
        return()
    endif()
    math(EXPR _timeout "${timeout} * ${QGC_VALGRIND_TIMEOUT_MULTIPLIER}")
    _qgc_function_timeout(_function_timeout_ms ${_timeout})
    list(JOIN ARGN "]==] [==[" _command)
    set(_test "add_test(${name} [==[${_command}]==])\nset_tests_properties(${name} PROPERTIES TIMEOUT ${_timeout} WORKING_DIRECTORY [==[${CMAKE_BINARY_DIR}]==]")
    foreach(
        _property IN
        ITEMS
            ENVIRONMENT
            ENVIRONMENT_MODIFICATION
            FAIL_REGULAR_EXPRESSION
            LABELS
            PROCESSORS
            RESOURCE_LOCK
            SKIP_REGULAR_EXPRESSION
    )
        get_test_property(${name} ${_property} _value)
        if(_value)
            string(REGEX REPLACE "QTEST_FUNCTION_TIMEOUT=[0-9]+" "QTEST_FUNCTION_TIMEOUT=${_function_timeout_ms}" _value "${_value}")
            string(APPEND _test " ${_property} [==[${_value}]==]")
        endif()
    endforeach()
    set_property(GLOBAL APPEND_STRING PROPERTY QGC_MEMCHECK_TESTS "${_test})\n")
endfunction()

# Writes the list where the check-memcheck targets (Sanitizers.cmake) run ctest.
function(_qgc_generate_memcheck_tests)
    get_property(_tests GLOBAL PROPERTY QGC_MEMCHECK_TESTS)
    if(_tests)
        set(_directory "${CMAKE_BINARY_DIR}/memcheck/$<CONFIG>")
        file(
            GENERATE
            OUTPUT "${_directory}/CTestTestfile.cmake"
            CONTENT "${_tests}"
        )
        file(
            GENERATE
            OUTPUT "${_directory}/CTestCustom.cmake"
            INPUT "${CMAKE_BINARY_DIR}/CTestCustom.cmake"
        )
        # `ctest -T` reads the tests of the BuildDirectory named here, not of its --test-dir.
        file(READ "${CMAKE_BINARY_DIR}/DartConfiguration.tcl" _configuration)
        string(REGEX REPLACE "(\nBuildDirectory: )[^\n]*" "\\1${_directory}" _configuration "${_configuration}")
        file(
            GENERATE
            OUTPUT "${_directory}/DartConfiguration.tcl"
            CONTENT "${_configuration}"
        )
    endif()
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _qgc_generate_memcheck_tests)

# Qt Test aborts when a test function runs this long, and prints the stacks, which takes 15 seconds or more. That must
# end before CTest kills the suite, but start only after a wait of TestTimeout::longMs(), a minute on CI, has reported
# its failure. CMake.QGCTestTimeoutOrder checks both for every default limit.
function(_qgc_function_timeout out_var timeout)
    math(EXPR _milliseconds "${timeout} * 1000 * 2 / 3")
    set(${out_var}
        ${_milliseconds}
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# add_qgc_test()
# ----------------------------------------------------------------------------
# Registers a test with CTest and configures properties.
#
# Arguments:
#   suites              - Class name given to UT_REGISTER_TEST, or a list of lightweight suites to run together
#   LIGHTWEIGHT         - The suites need only QCoreApplication: no QML, vehicles, SettingsManager or tile cache, and
#                         qgcApp() is null. The test runner then starts nothing else.
#   LABELS label...     - Test labels for filtering (Unit, Integration, Slow, etc.)
#   TIMEOUT seconds     - Override default timeout
#   RESOURCE_LOCK res.. - Resources that prevent parallel execution
#   PROCESSORS count    - CTest slots the test takes, of which CI and `just test` have two per CPU (default 1, for the
#                         many tests that mostly wait; QGC_TEST_PROCESSORS sets a directory's default)
#   SHARDS count        - Split the test functions across count CTest entries
#                         (<test_name>.1 .. <test_name>.<count>) that can run in parallel
#
# Labels:
#   Unit        - Fast, isolated tests (60s timeout)
#   Integration - Tests requiring multiple components (120s timeout)
#   Slow        - Long-running tests (180s timeout)
#   Flaky       - Tests with intermittent failures (excluded from CI)
#   Network     - Tests requiring network access (excluded from CI)
#   NoSanitizer - Tests incompatible with ASan/UBSan (excluded from sanitizer CI)
#   NoThreadSanitizer - Tests that fail under ThreadSanitizer (excluded from ThreadSanitizer CI)
#
# Example:
#   add_qgc_test(ParameterManagerTest LABELS Integration Vehicle SHARDS 3)
function(add_qgc_test suites)
    # cmake-lint: disable=R0912,R0915
    cmake_parse_arguments(PARSE_ARGV 1 ARG "LIGHTWEIGHT" "TIMEOUT;SHARDS;PROCESSORS" "LABELS;RESOURCE_LOCK;SKIP_REGEX;ENV_MODIFICATION")
    if(NOT suites)
        message(FATAL_ERROR "add_qgc_test: test name is required")
    endif()
    foreach(_suite IN LISTS suites)
        if(NOT _suite MATCHES "^[A-Za-z0-9_.+-]+$")
            message(FATAL_ERROR "add_qgc_test(${_suite}): test name contains unsafe characters")
        endif()
    endforeach()
    list(JOIN suites "." test_name)
    list(LENGTH suites _suite_count)
    if(DEFINED ARG_SHARDS AND _suite_count GREATER 1)
        message(FATAL_ERROR "add_qgc_test(${test_name}): SHARDS requires a single suite")
    endif()
    if(ARG_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "add_qgc_test(${test_name}): missing values for: ${ARG_KEYWORDS_MISSING_VALUES}")
    endif()
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "add_qgc_test(${test_name}): unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(DEFINED ARG_TIMEOUT AND NOT ARG_TIMEOUT MATCHES "^[0-9]+$")
        message(FATAL_ERROR "add_qgc_test(${test_name}): TIMEOUT must be a non-negative integer")
    endif()
    if(DEFINED ARG_SHARDS AND (NOT ARG_SHARDS MATCHES "^[0-9]+$" OR ARG_SHARDS LESS 2))
        message(FATAL_ERROR "add_qgc_test(${test_name}): SHARDS must be an integer greater than 1")
    endif()

    if(NOT DEFINED ARG_PROCESSORS)
        set(ARG_PROCESSORS 1)
        if(DEFINED QGC_TEST_PROCESSORS)
            set(ARG_PROCESSORS ${QGC_TEST_PROCESSORS})
        endif()
    endif()
    if(NOT ARG_PROCESSORS MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "add_qgc_test(${test_name}): PROCESSORS must be a positive integer")
    endif()

    # The runner still knows the labels and the name of each individual suite.
    list(TRANSFORM ARG_LABELS REPLACE "(.+)" "QStringLiteral(\"\\1\")" OUTPUT_VARIABLE _label_literals)
    list(JOIN _label_literals ", " _label_literals)
    set(_test_command $<TARGET_FILE:QGCUnitTests>)
    foreach(_suite IN LISTS suites)
        set_property(GLOBAL APPEND_STRING PROPERTY QGC_TEST_LABEL_ENTRIES "        {QStringLiteral(\"${_suite}\"), {${_label_literals}}},\n")
        if(ARG_LIGHTWEIGHT)
            set_property(GLOBAL APPEND_STRING PROPERTY QGC_TEST_LIGHTWEIGHT_ENTRIES "        QStringLiteral(\"${_suite}\"),\n")
        endif()
        list(APPEND _test_command --unittest:${_suite})
    endforeach()
    list(APPEND _test_command --allow-multiple)
    if(QGC_TEST_ONSCREEN)
        list(APPEND _test_command --onscreen)
    endif()

    if(DEFINED ARG_TIMEOUT)
        set(_timeout ${ARG_TIMEOUT})
    elseif("Slow" IN_LIST ARG_LABELS)
        set(_timeout ${QGC_TEST_TIMEOUT_SLOW})
    elseif("Integration" IN_LIST ARG_LABELS)
        set(_timeout ${QGC_TEST_TIMEOUT_INTEGRATION})
    elseif("Unit" IN_LIST ARG_LABELS)
        set(_timeout ${QGC_TEST_TIMEOUT_UNIT})
    else()
        set(_timeout ${QGC_TEST_TIMEOUT_DEFAULT})
    endif()

    set(_base_test_env "")
    if(NOT QGC_TEST_ONSCREEN)
        # Offscreen plugin + software Quick backend; LIBGL_ALWAYS_SOFTWARE forces the
        # GLX path (under xvfb, see cmake_helper.py) onto Mesa llvmpipe, no GPU needed.
        list(PREPEND _base_test_env "QT_QPA_PLATFORM=offscreen" "QT_QUICK_BACKEND=software" "LIBGL_ALWAYS_SOFTWARE=1")
    endif()

    # The GStreamer SDK's DLLs are beside the app only once it is installed. giolibproxy.dll also needs the library that
    # the SDK keeps in lib/libproxy.
    if(WIN32
       AND QGC_ENABLE_GST_VIDEOSTREAMING
       AND QGC_GST_RESOLVED_ROOT
    )
        foreach(_gst_dir IN ITEMS lib/libproxy bin)
            cmake_path(APPEND QGC_GST_RESOLVED_ROOT "${_gst_dir}" OUTPUT_VARIABLE _gst_path)
            cmake_path(NATIVE_PATH _gst_path _gst_path)
            list(APPEND ARG_ENV_MODIFICATION "PATH=path_list_prepend:${_gst_path}")
        endforeach()
    endif()

    if(_timeout GREATER 0)
        _qgc_function_timeout(_function_timeout_ms ${_timeout})
        list(APPEND _base_test_env "QTEST_FUNCTION_TIMEOUT=${_function_timeout_ms}")
    endif()

    # Budget for the whole process without relaxing Qt Test's per-function limit.
    if(_suite_count GREATER 1)
        math(EXPR _timeout "${_timeout} * ${_suite_count}")
    endif()

    # Shard index 0 registers the unsharded test
    set(_shard_indices 0)
    if(DEFINED ARG_SHARDS)
        set(_shard_indices "")
        foreach(_shard RANGE 1 ${ARG_SHARDS} 1)
            list(APPEND _shard_indices ${_shard})
        endforeach()
    endif()

    foreach(_shard IN LISTS _shard_indices)
        if(_shard)
            set(_ctest_name "${test_name}.${_shard}")
            set(_ctest_command ${_test_command} --unittest-shard:${_shard}/${ARG_SHARDS})
        else()
            set(_ctest_name "${test_name}")
            set(_ctest_command ${_test_command})
        endif()

        add_test(
            NAME ${_ctest_name}
            COMMAND ${_ctest_command}
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        )

        # Per-test isolated temp dir so tests writing under QDir::tempPath() /
        # QStandardPaths::TempLocation (both honor TMPDIR on Unix, TMP/TEMP on
        # Windows) never collide. This needs no C++ change — QTemporaryDir and
        # QStandardPaths pick it up.
        set(_test_env ${_base_test_env})
        # Bound the path length even for a batch of long C++ class names.
        if(_suite_count GREATER 1)
            list(GET suites 0 _temp_name)
        else()
            set(_temp_name "${_ctest_name}")
        endif()
        set(_test_tmpdir "${CMAKE_BINARY_DIR}/test-tmp/${_temp_name}")
        file(MAKE_DIRECTORY "${_test_tmpdir}")
        list(APPEND _test_env "TMPDIR=${_test_tmpdir}")
        if(WIN32)
            list(APPEND _test_env "TMP=${_test_tmpdir}" "TEMP=${_test_tmpdir}")
        endif()

        set_tests_properties(
            ${_ctest_name}
            PROPERTIES
                TIMEOUT ${_timeout}
                PROCESSORS ${ARG_PROCESSORS}
                ENVIRONMENT "${_test_env}"
                FAIL_REGULAR_EXPRESSION "FAIL!;Segmentation fault"
        )

        if(ARG_LABELS)
            set_tests_properties(${_ctest_name} PROPERTIES LABELS "${ARG_LABELS}")
        endif()

        if(ARG_SKIP_REGEX)
            set_tests_properties(${_ctest_name} PROPERTIES SKIP_REGULAR_EXPRESSION "${ARG_SKIP_REGEX}")
        endif()

        if(ARG_ENV_MODIFICATION)
            set_tests_properties(${_ctest_name} PROPERTIES ENVIRONMENT_MODIFICATION "${ARG_ENV_MODIFICATION}")
        endif()

        # Resource locking for tests that can't run in parallel
        if(ARG_RESOURCE_LOCK)
            set_tests_properties(${_ctest_name} PROPERTIES RESOURCE_LOCK "${ARG_RESOURCE_LOCK}")
        endif()

        _qgc_add_memcheck_test(${_ctest_name} ${_timeout} ${_ctest_command})
    endforeach()

endfunction()

# ----------------------------------------------------------------------------
# add_qgc_test_suites()
# ----------------------------------------------------------------------------
# Adds each suite, <path>.cc and <path>.h, to QGCUnitTests and registers it with add_qgc_test() under its file name.
#
# Arguments:
#   path...             - Suites, relative to the calling directory
#   LIGHTWEIGHT path... - LIGHTWEIGHT suites of add_qgc_test(). Up to QGC_TEST_BATCH_SIZE of a call share a process, if
#                         they are plain Unit suites
#   SEPARATE path...    - LIGHTWEIGHT suites which take more than about half a second, each in a process of its own
#   LABELS label...     - As for add_qgc_test(), and followed by any other options of it; all apply to each suite
#
# Example:
#   add_qgc_test_suites(FirmwarePluginTest LIGHTWEIGHT Parsing/ParserTest Parsing/WriterTest LABELS Unit Vehicle)
function(add_qgc_test_suites)
    list(FIND ARGN LABELS _options_start)
    if(_options_start LESS 1)
        message(FATAL_ERROR "add_qgc_test_suites: expected suites followed by LABELS: ${ARGN}")
    endif()
    list(SUBLIST ARGN 0 ${_options_start} _suites)
    list(SUBLIST ARGN ${_options_start} -1 _options)

    # Only combine plain Unit suites, whose labels match as they are of one call.
    set(_batch_size 1)
    if(NOT QGC_TEST_ONSCREEN
       AND "Unit" IN_LIST _options
       AND NOT "${_options}" MATCHES "(^|;)(Integration|Slow|Flaky|Network|TIMEOUT|SHARDS|PROCESSORS|RESOURCE_LOCK|SKIP_REGEX|ENV_MODIFICATION)(;|$)"
    )
        set(_batch_size ${QGC_TEST_BATCH_SIZE})
    endif()
    set(_kind "")
    set(_batch "")
    foreach(_suite IN LISTS _suites)
        if(_suite MATCHES "^(LIGHTWEIGHT|SEPARATE)$")
            set(_kind ${_suite})
            continue()
        endif()
        target_sources(
            QGCUnitTests
            PRIVATE
                ${_suite}.cc
                ${_suite}.h
        )
        get_filename_component(_suite_name "${_suite}" NAME)
        if(_kind STREQUAL "LIGHTWEIGHT")
            list(APPEND _batch "${_suite_name}")
            list(LENGTH _batch _size)
            if(_size EQUAL _batch_size)
                add_qgc_test("${_batch}" LIGHTWEIGHT ${_options})
                set(_batch "")
            endif()
        elseif(_kind STREQUAL "SEPARATE")
            add_qgc_test("${_suite_name}" LIGHTWEIGHT ${_options})
        else()
            add_qgc_test("${_suite_name}" ${_options})
        endif()
    endforeach()
    if(_batch)
        add_qgc_test("${_batch}" LIGHTWEIGHT ${_options})
    endif()
endfunction()

# ----------------------------------------------------------------------------
# Sanitizer Runtime Options
# ----------------------------------------------------------------------------
# Every test halts on its first sanitizer report so findings fail it, as in CI. These replace any
# *SAN_OPTIONS in the caller's environment; run a test executable directly to try other options.

# Appends test_environment to the ENVIRONMENT of every test in directory and its subdirectories.
function(_qgc_append_test_environment directory test_environment)
    get_property(
        _tests
        DIRECTORY "${directory}"
        PROPERTY TESTS
    )
    if(_tests)
        set_property(
            TEST ${_tests}
            DIRECTORY "${directory}"
            APPEND
            PROPERTY ENVIRONMENT "${test_environment}"
        )
    endif()
    get_property(
        _subdirectories
        DIRECTORY "${directory}"
        PROPERTY SUBDIRECTORIES
    )
    foreach(_subdirectory IN LISTS _subdirectories)
        _qgc_append_test_environment("${_subdirectory}" "${test_environment}")
    endforeach()
endfunction()

# Sets the enabled sanitizers' runtime options for every test in the tree.
function(_qgc_apply_sanitizer_test_environment)
    set(_dir "${CMAKE_BINARY_DIR}")
    set(_options)
    if(QGC_ENABLE_ASAN)
        if(QGC_TEST_DETECT_LEAKS)
            set(_detect_leaks 1)
        else()
            set(_detect_leaks 0)
        endif()
        list(APPEND _options "ASAN_OPTIONS=detect_leaks=${_detect_leaks}:halt_on_error=1:check_initialization_order=1" "LSAN_OPTIONS=suppressions=${_dir}/asan_suppressions.txt")
    endif()
    if(QGC_ENABLE_UBSAN)
        list(APPEND _options "UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:suppressions=${_dir}/ubsan_suppressions.txt")
    endif()
    if(QGC_ENABLE_TSAN)
        # Qt, GLib and GStreamer are built without TSan. Their own accesses would fail most tests, and so would a QMutex
        # that QGC's code locks through Qt's annotated header and the Qt library unlocks unseen.
        list(APPEND _options "TSAN_OPTIONS=second_deadlock_stack=1:halt_on_error=1:ignore_noninstrumented_modules=1:report_mutex_bugs=0:suppressions=${_dir}/tsan_suppressions.txt")
    endif()
    if(QGC_ENABLE_MSAN)
        list(APPEND _options "MSAN_OPTIONS=halt_on_error=1")
    endif()
    if(_options)
        _qgc_append_test_environment("${CMAKE_CURRENT_SOURCE_DIR}" "${_options}")
    endif()
endfunction()

# Runs once the whole tree is configured, so tests registered with add_test(), such as the standalone
# library and portable tests, get the same options.
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _qgc_apply_sanitizer_test_environment)
