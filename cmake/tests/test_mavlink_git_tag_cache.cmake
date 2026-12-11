cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/../GStreamer/tests/_assert.cmake")

foreach(_required IN ITEMS QGC_MODULE_DIR FIXTURE_SOURCE_DIR WORK_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(_sandbox "${WORK_DIR}")

# _qgc_configure_and_check(<name> <expected> <default> [<cache arguments>...])
# Configures the fixture and checks its resolved pin.
function(_qgc_configure_and_check name expected default)
    set(_build_dir "${_sandbox}/${name}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${FIXTURE_SOURCE_DIR}" -B "${_build_dir}" "-DQGC_MODULE_DIR=${QGC_MODULE_DIR}" "-DQGC_MAVLINK_GIT_TAG_DEFAULT=${default}" ${ARGN}
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "MAVLink tag fixture configure failed:\n${_output}${_error}")
    endif()

    file(READ "${_build_dir}/mavlink-tag.txt" _actual)
    qgc_test_assert_streq("${name}" "${expected}" "${_actual}")
endfunction()

_qgc_configure_and_check(automatic-update "old-pin" "old-pin")
_qgc_configure_and_check(automatic-update "newer-pin" "newer-pin")

_qgc_configure_and_check(preserve-custom "custom-pin" "old-pin" "-DQGC_MAVLINK_GIT_TAG=custom-pin")
_qgc_configure_and_check(preserve-custom "custom-pin" "newer-pin")

_qgc_configure_and_check(migrate-legacy "newer-pin" "newer-pin" "-DQGC_MAVLINK_GIT_TAG=87da370c02e40f6f9a2eacf1b162d7f07e640467")

_qgc_configure_and_check(preserve-legacy "newer-pin" "newer-pin")
_qgc_configure_and_check(preserve-legacy "87da370c02e40f6f9a2eacf1b162d7f07e640467" "newer-pin" "-DQGC_MAVLINK_GIT_TAG=87da370c02e40f6f9a2eacf1b162d7f07e640467")

_qgc_configure_and_check(overlay-override "overlay-pin" "newer-pin" "-DQGC_TEST_CACHE_OVERRIDE=overlay-pin")
_qgc_configure_and_check(normal-override "normal-pin" "newer-pin" "-DQGC_TEST_NORMAL_OVERRIDE=normal-pin")
