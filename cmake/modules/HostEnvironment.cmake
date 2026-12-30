include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/BuildConfigReader.cmake")

# Checks of the shell QGC is configured from, which can change a build without a trace in its options.

# cmakelang reads set(ENV{<name>}) as a variable name, and does not know file(REAL_PATH).
# cmake-lint: disable=C0103,E1126

# qgc_skip_ccache_links()
# Takes directories that hold only compiler names linking to ccache, such as Debian's and Fedora's /usr/lib*/ccache, out
# of this configure's PATH. Under QGC's launcher such a link runs ccache on ccache, and the outer one hashes the inner
# one in place of the compiler, so a compiler update keeps hitting old objects. Call it before project().
function(qgc_skip_ccache_links)
    if(CMAKE_HOST_WIN32)
        return()
    endif()
    string(REPLACE ":" ";" _path "$ENV{PATH}")
    set(_dirs "${_path}")
    list(REMOVE_DUPLICATES _dirs)
    foreach(_dir IN LISTS _dirs)
        # Most directories have no compiler, or a real one, and are not listed.
        foreach(_name IN ITEMS cc c++ gcc g++ clang clang++)
            _qgc_is_ccache("${_dir}/${_name}" _links_only)
            if(_links_only)
                break()
            endif()
        endforeach()
        if(NOT _links_only)
            continue()
        endif()
        # /usr/local/bin may hold such links too, beside programs that must stay visible.
        file(GLOB _programs "${_dir}/*")
        foreach(_program IN LISTS _programs)
            _qgc_is_ccache("${_program}" _links_only)
            if(NOT _links_only OR _program MATCHES "/ccache$")
                set(_links_only FALSE)
                break()
            endif()
        endforeach()
        if(_links_only)
            message(STATUS "QGC: looking for the compiler behind the ccache links in ${_dir}")
            list(REMOVE_ITEM _path "${_dir}")
        endif()
    endforeach()
    list(JOIN _path ":" _path)
    set(ENV{PATH} "${_path}")
endfunction()

# qgc_warn_ccache_compiler()
# Reports a compiler that links to ccache all the same: one chosen explicitly, or by an older build directory.
function(qgc_warn_ccache_compiler)
    foreach(_language IN ITEMS C CXX)
        _qgc_is_ccache("${CMAKE_${_language}_COMPILER}" _is_ccache)
        if(_is_ccache)
            message(
                WARNING "QGC: CMAKE_${_language}_COMPILER (${CMAKE_${_language}_COMPILER}) is a link to ccache, so ccache runs twice and misses compiler updates. "
                        "Name the real compiler, or delete the build directory to let CMake find it."
            )
        endif()
    endforeach()
endfunction()

# qgc_warn_old_ccache()
# Reports a ccache older than the release QGC pins: 4.11.3 fails to compile precompiled headers with MSVC.
function(qgc_warn_old_ccache)
    if(NOT QGC_CACHE_PROGRAM)
        return()
    endif()
    execute_process(
        COMMAND "${QGC_CACHE_PROGRAM}" --version
        OUTPUT_VARIABLE _output
        ERROR_QUIET
    )
    qgc_config_read(_pinned tools ccache version)
    if(_output MATCHES "^ccache version ([0-9.]+)" AND CMAKE_MATCH_1 VERSION_LESS _pinned)
        message(
            WARNING "QGC: ccache ${CMAKE_MATCH_1} (${QGC_CACHE_PROGRAM}) is older than ${_pinned}, which QGC is built with. "
                    "Install that one into tools/.venv with 'just deps', then configure with --fresh to use it."
        )
    endif()
endfunction()

# qgc_warn_build_environment()
# Names the environment variables that change compiler flags or CMake's searches; a shell profile or an activated conda
# environment sets some of them.
function(qgc_warn_build_environment)
    set(_set "")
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
        if(NOT "$ENV{${_name}}" STREQUAL "")
            list(APPEND _set "${_name}")
        endif()
    endforeach()
    if(_set)
        list(JOIN _set ", " _set)
        message(WARNING "QGC: the environment changes this build: ${_set}. Unset what you did not mean to apply to QGC.")
    endif()
endfunction()

# Sets out_var to whether program is ccache or a link to it.
function(_qgc_is_ccache program out_var)
    set(${out_var}
        FALSE
        PARENT_SCOPE
    )
    if(IS_ABSOLUTE "${program}" AND EXISTS "${program}")
        file(REAL_PATH "${program}" _real)
        if(_real MATCHES "/ccache[^/]*$")
            set(${out_var}
                TRUE
                PARENT_SCOPE
            )
        endif()
    endif()
endfunction()

# qgc_record_cmake()
# Records which CMake configured the build directory, for tools/configure.py, and reports a change. CMake writes its own
# path into the build commands, so another one, even of the same version, runs most of them again. Call it last, so a
# CMake that cannot configure QGC is not recorded.
function(qgc_record_cmake)
    if(_QGC_CMAKE_COMMAND
       AND NOT _QGC_CMAKE_COMMAND STREQUAL CMAKE_COMMAND
       AND EXISTS "${_QGC_CMAKE_COMMAND}"
    )
        message(
            WARNING "QGC: ${_QGC_CMAKE_COMMAND} configured this build directory before. The next build runs most steps again, because ${CMAKE_COMMAND} "
                    "configured it now. Use one of them for this directory; 'just configure' keeps the last one."
        )
    endif()
    set(_QGC_CMAKE_COMMAND
        "${CMAKE_COMMAND}"
        CACHE INTERNAL "CMake that last configured this build directory"
    )
endfunction()
