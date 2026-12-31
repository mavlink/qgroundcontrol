cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/tests/_assert.cmake")

string(RANDOM _id)
set(_dir "${CMAKE_CURRENT_BINARY_DIR}/runner-timings-${_id}")
set(ENV{QGC_TEST_TIMINGS} "${_dir}")
set(ENV{QGC_TEST_ORDER} 7729)
foreach(_run IN ITEMS first second)
    execute_process(
        COMMAND "${TEST_EXE}" --unittest:UnitTestLogExpectationTest --unittest:QGCCommandLineParserTest::_testParseUnitTestShard:last --allow-multiple COMMAND_ERROR_IS_FATAL ANY
    )
endforeach()

file(GLOB _reports "${_dir}/*.jsonl")
list(LENGTH _reports _count)
qgc_test_assert_streq("One report per process" 2 "${_count}")
foreach(_report IN LISTS _reports)
    file(STRINGS "${_report}" _lines ENCODING UTF-8)
    list(POP_FRONT _lines _first)
    string(JSON _startup GET "${_first}" startupMs)
    qgc_test_assert_matches("Startup" "^[0-9]+$" "${_startup}")
    set(_order "")
    foreach(_entry IN LISTS _lines)
        string(JSON _suite GET "${_entry}" suite)
        list(APPEND _order "${_suite}")
        foreach(_field IN ITEMS setupMs teardownMs elapsedMs)
            string(JSON _time GET "${_entry}" ${_field})
            qgc_test_assert_matches("${_field}" "^[0-9]+$" "${_time}")
        endforeach()
        if(_suite STREQUAL "QGCCommandLineParserTest")
            string(
                JSON
                _row
                GET
                "${_entry}"
                rows
                0
                name
            )
            qgc_test_assert_streq("Selected row" "_testParseUnitTestShard [last]" "${_row}")
        endif()
    endforeach()
    qgc_test_assert_in_list("Recorded parser suite" QGCCommandLineParserTest _order)
    qgc_test_assert_in_list("Recorded log suite" UnitTestLogExpectationTest _order)
    if(DEFINED _previous)
        qgc_test_assert_streq("Reproducible suite order" "${_previous}" "${_order}")
    endif()
    set(_previous "${_order}")
endforeach()
file(REMOVE_RECURSE "${_dir}")
