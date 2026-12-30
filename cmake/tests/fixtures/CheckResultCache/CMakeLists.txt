# cmake-lint: disable=C0103
cmake_minimum_required(VERSION 3.25)

project(QGCCheckResultCache LANGUAGES C)

if(NOT QGC_MODULE_DIR)
    message(FATAL_ERROR "QGC_MODULE_DIR is required")
endif()

include(CheckCSourceCompiles)
include(CheckIncludeFile)
include(CheckSymbolExists)
include(CheckTypeSize)
include("${QGC_MODULE_DIR}/modules/CheckResultCache.cmake")

option(QGC_FIXTURE_FEATURE "Stand-in for a switch that may decide a check outside the groups" OFF)
option(QGC_VERBOSE_CONFIGURE "Decides only what a configure prints" OFF)

qgc_restore_check_results()

# A multi-architecture size mismatch caches 0 and keeps its per-architecture map in the build tree.
set(FIXTURE_SIZE_MAP
    0
    CACHE INTERNAL "CHECK_TYPE_SIZE: sizeof(long double)"
)
set(HAVE_FIXTURE_SIZE_MAP
    TRUE
    CACHE INTERNAL "Result of TRY_COMPILE"
)
set(FIXTURE_UNRELATED
    "state"
    CACHE INTERNAL "Unrelated internal state"
)

set(_seeded "")
foreach(_var IN ITEMS FIXTURE_HAVE_STDIO_H FIXTURE_MISSING_HEADER FIXTURE_HAVE_PRINTF FIXTURE_SIZEOF_INT HAVE_FIXTURE_SIZEOF_INT FIXTURE_COMPILES)
    if(DEFINED CACHE{${_var}})
        list(APPEND _seeded "${_var}")
    endif()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/seeded.txt" "${_seeded}")

check_include_file(stdio.h FIXTURE_HAVE_STDIO_H)
check_include_file(qgc_check_result_cache_missing.h FIXTURE_MISSING_HEADER)
check_symbol_exists(printf stdio.h FIXTURE_HAVE_PRINTF)
check_type_size(int FIXTURE_SIZEOF_INT)
check_c_source_compiles("int main(void) { return 0; }" FIXTURE_COMPILES)

set(_groups "")
foreach(_group IN ITEMS first second)
    set(_input "${CMAKE_BINARY_DIR}/${_group}.txt")
    file(WRITE "${_input}" "${${_group}_VERSION}")
    qgc_begin_check_group("${_group}" FILES "${_input}" OPTIONS "^${_group}_OPTION")
    if(DEFINED CACHE{FIXTURE_${_group}})
        list(APPEND _groups "${_group}")
    endif()
    check_include_file(stdlib.h FIXTURE_${_group})
    qgc_end_check_group("${_group}")
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/groups.txt" "${_groups}")

file(WRITE "${CMAKE_BINARY_DIR}/results.txt" "${FIXTURE_HAVE_STDIO_H}|${FIXTURE_MISSING_HEADER}|${FIXTURE_HAVE_PRINTF}|${FIXTURE_SIZEOF_INT}|"
                                             "${HAVE_FIXTURE_SIZEOF_INT}|${FIXTURE_COMPILES}|${FIXTURE_SIZEOF_INT_CODE}"
)
