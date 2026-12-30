cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../modules/HostEnvironment.cmake")

qgc_test_sandbox(_root host-environment)

file(WRITE "${_root}/bin/ccache" "")
file(WRITE "${_root}/real/c++" "")
file(MAKE_DIRECTORY "${_root}/links" "${_root}/mixed")
foreach(_link IN ITEMS links/c++ links/g++-14 mixed/c++)
    file(CREATE_LINK "${_root}/bin/ccache" "${_root}/${_link}" SYMBOLIC)
endforeach()
file(WRITE "${_root}/mixed/tool" "")

set(ENV{PATH} "${_root}/links:${_root}/mixed:${_root}/real:${_root}/bin:${_root}/links")
qgc_skip_ccache_links()
qgc_test_assert_streq("only the directory of ccache links is hidden" "${_root}/mixed:${_root}/real:${_root}/bin" "$ENV{PATH}")

# message(WARNING) as a value, so the reports can be compared.
function(message mode)
    if(mode STREQUAL "WARNING")
        list(JOIN ARGN "" _text)
        set_property(GLOBAL APPEND PROPERTY _qgc_warnings "${_text}")
    else()
        _message(${mode} ${ARGN})
    endif()
endfunction()

# Fails unless the calls since the last check warned once per pattern in ARGN, in that order.
function(_qgc_expect_warnings case)
    get_property(_warnings GLOBAL PROPERTY _qgc_warnings)
    set_property(GLOBAL PROPERTY _qgc_warnings "")
    list(LENGTH _warnings _count)
    list(LENGTH ARGN _expected)
    qgc_test_assert_streq("${case}: number of warnings" "${_expected}" "${_count}")
    foreach(_warning _pattern IN ZIP_LISTS _warnings ARGN)
        if(NOT _warning MATCHES "${_pattern}")
            message(FATAL_ERROR "ASSERT [${case}]: '${_warning}' does not match '${_pattern}'")
        endif()
    endforeach()
    qgc_test_pass("${case}")
endfunction()

set(CMAKE_C_COMPILER "${_root}/real/c++")
set(CMAKE_CXX_COMPILER "${_root}/mixed/c++")
qgc_warn_ccache_compiler()
_qgc_expect_warnings("a compiler that links to ccache" "CMAKE_CXX_COMPILER \\([^)]*/mixed/c\\+\\+\\)")

# <printed version>|<warning pattern>, against a pin of 4.14.4
# cmake-lint: disable=E1126
set(QGC_BUILD_CONFIG_CONTENT [[{"tools": {"ccache": {"version": "4.14.4"}}}]])
set(QGC_CACHE_PROGRAM "${_root}/versioned/ccache")
foreach(_case IN ITEMS "ccache version 4.11.3|ccache 4\\.11\\.3 .* older than 4\\.14\\.4" "ccache version 4.14.4|" "ccache version 4.15|" "sccache 0.8.1|")
    qgc_test_split("${_case}" _version _pattern)
    file(WRITE "${QGC_CACHE_PROGRAM}" "#!/bin/sh\necho '${_version}'\n")
    file(CHMOD "${QGC_CACHE_PROGRAM}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    qgc_warn_old_ccache()
    _qgc_expect_warnings("${_version}" ${_pattern})
endforeach()

foreach(
    _name IN
    ITEMS
        CFLAGS
        CXXFLAGS
        LDFLAGS
        CPATH
        C_INCLUDE_PATH
        CPLUS_INCLUDE_PATH
        LIBRARY_PATH
        CMAKE_PREFIX_PATH
        CMAKE_INCLUDE_PATH
        CMAKE_LIBRARY_PATH
        CMAKE_PROGRAM_PATH
)
    unset(ENV{${_name}})
endforeach()
qgc_warn_build_environment()
_qgc_expect_warnings("a clean environment")
set(ENV{CXXFLAGS} "-O1")
# cmake-lint: disable=W0106
set(ENV{CMAKE_PREFIX_PATH} "/opt/conda")
qgc_warn_build_environment()
_qgc_expect_warnings("variables that change the build" "this build: CXXFLAGS, CMAKE_PREFIX_PATH\\.")

# The CMake recorded in the build directory|<warning pattern>
foreach(_case IN ITEMS "|" "${CMAKE_COMMAND}|" "${_root}/removed/cmake|" "${_root}/bin/ccache|/bin/ccache configured this build directory before")
    qgc_test_split("${_case}" _recorded _pattern)
    set(_QGC_CMAKE_COMMAND
        "${_recorded}"
        CACHE INTERNAL ""
    )
    qgc_record_cmake()
    _qgc_expect_warnings("recorded CMake '${_recorded}'" ${_pattern})
    qgc_test_assert_streq("this CMake is recorded" "${CMAKE_COMMAND}" "${_QGC_CMAKE_COMMAND}")
endforeach()
