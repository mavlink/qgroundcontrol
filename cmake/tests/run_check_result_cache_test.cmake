cmake_minimum_required(VERSION 3.25)

# A fresh configure seeds the results an earlier configure saved for the same fingerprint, and
# saves only check results: never unrelated cache state or per-architecture type-size maps.

foreach(_required IN ITEMS QGC_MODULE_DIR FIXTURE_SOURCE_DIR FIXTURE_BINARY_DIR GENERATOR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

set(_results_dir "${FIXTURE_BINARY_DIR}/results")
file(REMOVE_RECURSE "${FIXTURE_BINARY_DIR}")

# Configures the fixture into build-<name> and returns what it seeded and measured.
function(_qgc_configure_fixture name salt)
    set(_build "${FIXTURE_BINARY_DIR}/build-${name}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -G "${GENERATOR}" -S "${FIXTURE_SOURCE_DIR}" -B "${_build}" "-DQGC_MODULE_DIR=${QGC_MODULE_DIR}" "-DQGC_CHECK_RESULT_CACHE_DIR=${_results_dir}"
                "-DQGC_CHECK_RESULT_CACHE_SALT=${salt}" ${ARGN}
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "Check result cache fixture '${name}' failed to configure:\n${_output}${_error}")
    endif()
    foreach(_field IN ITEMS seeded results groups)
        file(READ "${_build}/${_field}.txt" _value)
        set(${_field}
            "${_value}"
            PARENT_SCOPE
        )
    endforeach()
endfunction()

set(_all_checks FIXTURE_HAVE_STDIO_H FIXTURE_MISSING_HEADER FIXTURE_HAVE_PRINTF FIXTURE_SIZEOF_INT HAVE_FIXTURE_SIZEOF_INT FIXTURE_COMPILES)

_qgc_configure_fixture(cold salt-a)
if(seeded OR groups)
    message(FATAL_ERROR "A cold configure seeded results: ${seeded} ${groups}")
endif()
set(_cold_results "${results}")
if(NOT _cold_results MATCHES "^1\\|\\|1\\|[0-9]+\\|TRUE\\|1\\|#define FIXTURE_SIZEOF_INT [0-9]+$")
    message(FATAL_ERROR "Unexpected cold check results: ${_cold_results}")
endif()

file(GLOB _saved "${_results_dir}/*.cmake")
list(LENGTH _saved _saved_count)
if(NOT _saved_count EQUAL 3)
    message(FATAL_ERROR "Expected three independent result files, found: ${_saved}")
endif()
set(_saved_content "")
foreach(_file IN LISTS _saved)
    file(READ "${_file}" _content)
    string(APPEND _saved_content "${_content}")
endforeach()
foreach(_var IN LISTS _all_checks)
    if(NOT _saved_content MATCHES "_qgc_check_result\\(\\[==\\[${_var}\\]==\\]")
        message(FATAL_ERROR "${_var} was not saved:\n${_saved_content}")
    endif()
endforeach()
foreach(_var IN ITEMS FIXTURE_UNRELATED FIXTURE_SIZE_MAP HAVE_FIXTURE_SIZE_MAP)
    if(_saved_content MATCHES "\\[==\\[${_var}\\]==\\]")
        message(FATAL_ERROR "${_var} must not be saved:\n${_saved_content}")
    endif()
endforeach()

_qgc_configure_fixture(warm salt-a)
if(NOT seeded STREQUAL _all_checks OR NOT groups STREQUAL "first;second")
    message(FATAL_ERROR "A warm configure seeded '${seeded}' and '${groups}', expected every check")
endif()
if(NOT results STREQUAL _cold_results)
    message(FATAL_ERROR "Seeded results '${results}' differ from measured '${_cold_results}'")
endif()

# A reconfigure still has the previous toolchain's checks in CMakeCache.txt.
_qgc_configure_fixture(warm reconfigured)
file(GLOB _after_reconfigure "${_results_dir}/*.cmake")
if(NOT _after_reconfigure STREQUAL _saved)
    message(FATAL_ERROR "An existing build tree published results under a new fingerprint")
endif()

_qgc_configure_fixture(other-project salt-a -DQGC_CHECK_RESULT_CACHE_DEPENDENCIES=changed)
if(seeded OR NOT groups STREQUAL "first;second")
    message(FATAL_ERROR "An unrelated dependency changed group reuse: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(other-first salt-a -Dfirst_VERSION=2)
if(NOT seeded STREQUAL _all_checks OR NOT groups STREQUAL "second")
    message(FATAL_ERROR "Changing the first group must invalidate only its own checks: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(other-first-option salt-a -Dfirst_OPTION_X=ON)
if(NOT seeded STREQUAL _all_checks OR NOT groups STREQUAL "second")
    message(FATAL_ERROR "An option of the first group must invalidate only its own checks: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(other-feature salt-a -DQGC_FIXTURE_FEATURE=ON)
if(seeded OR NOT groups STREQUAL "first;second")
    message(FATAL_ERROR "A QGC switch must invalidate only the checks outside the groups: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(verbose salt-a -DQGC_VERBOSE_CONFIGURE=ON)
if(NOT seeded STREQUAL _all_checks OR NOT groups STREQUAL "first;second")
    message(FATAL_ERROR "A switch that only changes messages invalidated checks: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(explicit salt-a -DFIXTURE_HAVE_PRINTF:INTERNAL=0)
if(NOT results MATCHES "^1\\|\\|0\\|")
    message(FATAL_ERROR "A seed replaced an explicit -D value: ${results}")
endif()

_qgc_configure_fixture(other-salt salt-b)
if(seeded OR groups)
    message(FATAL_ERROR "Results seeded across fingerprints: ${seeded} ${groups}")
endif()

_qgc_configure_fixture(other-policy salt-a -DCMAKE_POLICY_DEFAULT_CMP0075=OLD)
if(seeded OR groups)
    message(FATAL_ERROR "Results seeded across policy defaults: ${seeded} ${groups}")
endif()
file(GLOB _saved "${_results_dir}/*.cmake")
list(LENGTH _saved _saved_count)
if(NOT _saved_count EQUAL 13)
    message(FATAL_ERROR "Expected three groups for each policy/salt plus four changed inputs, found: ${_saved}")
endif()
