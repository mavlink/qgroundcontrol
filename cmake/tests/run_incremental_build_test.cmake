cmake_minimum_required(VERSION 3.25)

# tools/check_incremental_build.py passes for targets set up with QGC's modules, and finds each kind of needless build.

foreach(_required IN ITEMS QGC_SOURCE_DIR FIXTURE_SOURCE_DIR WORK_DIR PYTHON Qt6_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

# The check edits the sources.
file(REMOVE_RECURSE "${WORK_DIR}")
file(COPY "${FIXTURE_SOURCE_DIR}/" DESTINATION "${WORK_DIR}/source")

# Adds the fault to the fixture and expects the check to pass, or to report the problem.
function(_qgc_check_build fault problem)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${WORK_DIR}/source" -B "${WORK_DIR}/build" "-DQGC_MODULE_DIR=${QGC_SOURCE_DIR}/cmake" "-DQt6_DIR=${Qt6_DIR}"
                -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "-DFAULT=${fault}" OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(
        COMMAND "${PYTHON}" "${QGC_SOURCE_DIR}/tools/check_incremental_build.py" -B "${WORK_DIR}/build" --source Library.cc
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _output
    )
    message(STATUS "Fault '${fault}':\n${_output}")
    if(problem STREQUAL "")
        if(NOT _result EQUAL 0)
            message(FATAL_ERROR "The check failed without a fault")
        endif()
    elseif(_result EQUAL 0 OR NOT _output MATCHES "${problem}")
        message(FATAL_ERROR "The check did not report '${problem}'")
    endif()
endfunction()

_qgc_check_build("" "")

# qmltyperegistrar can rewrite identical output. Ninja must leave the compiler input untouched.
set(_registration "library_qmltyperegistrations.cpp")
file(TIMESTAMP "${WORK_DIR}/build/stable_${_registration}" _before "%s.%f")
file(TOUCH_NOCREATE "${WORK_DIR}/build/${_registration}")
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK_DIR}/build" --target "stable_${_registration}" COMMAND_ERROR_IS_FATAL ANY)
file(TIMESTAMP "${WORK_DIR}/build/stable_${_registration}" _after "%s.%f")
if(NOT _before OR NOT _before STREQUAL _after)
    message(FATAL_ERROR "Unchanged QML registration would be recompiled")
endif()

_qgc_check_build(stale "Unchanged build [^\n]*built again: never-written")
_qgc_check_build(configure "Reconfigure [^\n]*built again: [^\n]*Library\\.cc")
_qgc_check_build(include "Edit Library\\.cc [^\n]*built without need: [^\n]*Unrelated\\.cc")
