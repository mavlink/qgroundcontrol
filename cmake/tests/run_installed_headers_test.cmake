cmake_minimum_required(VERSION 3.25)

# A build repairs headers that configure installed when one was deleted or changed, and otherwise leaves them alone.

include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")

foreach(_required IN ITEMS QGC_MODULE_DIR FIXTURE_SOURCE_DIR WORK_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
set(_include "${WORK_DIR}/sdk/include")

# Configures the fixture with extra arguments.
function(_qgc_configure)
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${FIXTURE_SOURCE_DIR}" -B "${WORK_DIR}" "-DQGC_MODULE_DIR=${QGC_MODULE_DIR}" ${ARGN} OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endfunction()

# Builds, then checks that both headers are intact and how often they were installed so far, one "x" each.
function(_qgc_expect_installs label expected)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK_DIR}" OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${WORK_DIR}/installs.txt" _installs)
    qgc_test_assert_streq("${label}: installs" "${expected}" "${_installs}")
    file(READ "${_include}/libavcodec/version_major.h" _codec)
    file(READ "${_include}/libavformat/avformat.h" _format)
    qgc_test_assert_streq("${label}: headers" "codec\nformat\n" "${_codec}${_format}")
endfunction()

_qgc_configure(-DQGC_TEST_INTERRUPT=ON)
_qgc_configure(-DQGC_TEST_INTERRUPT=OFF)
_qgc_expect_installs("After an interrupted installation" "xx")
_qgc_configure()
_qgc_expect_installs("Unchanged" "xx")

file(REMOVE "${_include}/libavformat/avformat.h")
_qgc_expect_installs("After a header was deleted" "xxx")

# Make sees a change only in a later second.
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.1)
file(WRITE "${_include}/libavformat/avformat.h" "")
_qgc_expect_installs("After a header was truncated" "xxxx")
_qgc_expect_installs("Unchanged after the repairs" "xxxx")

include("${QGC_MODULE_DIR}/modules/InstalledHeaders.cmake")
# Only one of the two installed files is explicitly required.
function(_build_headers stage)
    file(APPEND "${WORK_DIR}/builds.txt" "x")
    file(WRITE "${stage}/include/primary.h" "primary")
    file(WRITE "${stage}/include/other.h" "other")
endfunction()

set(_cache "${WORK_DIR}/shared/headers")
qgc_ensure_artifact("${_cache}" _build_headers include/primary.h)
qgc_ensure_artifact("${_cache}" _build_headers include/primary.h)
file(READ "${WORK_DIR}/builds.txt" _builds)
qgc_test_assert_streq("Reuse complete artifact" "x" "${_builds}")
file(WRITE "${_cache}/include/other.h" "damaged")
qgc_ensure_artifact("${_cache}" _build_headers include/primary.h)
file(READ "${_cache}/include/other.h" _other)
qgc_test_assert_streq("Repair additional header" "other" "${_other}")
