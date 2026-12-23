# macdeployqt starts install_name_tool for every library path of every binary, over 8,000 times for QGC, and each start
# rewrites the whole file. Between these two calls a stand-in on PATH only records those changes; the second call applies
# them with one start per file, which gives the same bundle in half the time.
#
# cmakelang 0.6.13 does not recognize file(CONFIGURE) and file(CHMOD).
# cmake-lint: disable=C0103,E1126

# Puts the stand-in for `tool` first on PATH; other uses than `-change old new file` still run `tool`.
function(qgc_defer_install_names tool directory)
    file(REMOVE_RECURSE "${directory}")
    # dash starts faster than the bash that is macOS's /bin/sh
    set(_shell /bin/dash)
    if(NOT EXISTS "${_shell}")
        set(_shell /bin/sh)
    endif()
    file(
        CONFIGURE
        OUTPUT
        "${directory}/bin/install_name_tool"
        CONTENT
        [=[#!@_shell@
if [ "$#" -eq 4 ] && [ "$1" = -change ]; then
    printf '%s\t%s\t%s\n' "$4" "$2" "$3" >> '@directory@/changes'
else
    exec '@tool@' "$@"
fi
]=]
        @ONLY
    )
    file(CHMOD "${directory}/bin/install_name_tool" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    set(ENV{PATH} "${directory}/bin:$ENV{PATH}")
endfunction()

# Applies the recorded changes; relative file names start at `base_directory`, where the deploy tool ran.
function(qgc_apply_install_names tool directory base_directory)
    if(NOT EXISTS "${directory}/changes")
        return()
    endif()
    file(STRINGS "${directory}/changes" _lines)
    set(_changes "")
    foreach(_line IN LISTS _lines)
        # A library that the deploy tool did not find has no old name, so there is nothing to change
        if(_line MATCHES "\t\t")
            continue()
        endif()
        # The deploy tool names a file by its absolute path in one place and its relative path in another
        cmake_path(ABSOLUTE_PATH _line BASE_DIRECTORY "${base_directory}")
        list(APPEND _changes "${_line}")
    endforeach()
    list(REMOVE_DUPLICATES _changes)

    set(_files "")
    foreach(_change IN LISTS _changes)
        string(REPLACE "\t" ";" _change "${_change}")
        list(GET _change 0 _file)
        list(GET _change 1 2 _names)
        if(NOT _file IN_LIST _files)
            list(APPEND _files "${_file}")
        endif()
        string(MD5 _key "${_file}")
        list(APPEND _options_${_key} -change ${_names})
    endforeach()
    foreach(_file IN LISTS _files)
        string(MD5 _key "${_file}")
        execute_process(COMMAND "${tool}" ${_options_${_key}} "${_file}" COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
    list(LENGTH _files _count)
    message(STATUS "QGC: rewrote the library paths of ${_count} files")
endfunction()
