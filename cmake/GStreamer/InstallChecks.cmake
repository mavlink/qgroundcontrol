# What the install rules of Install.cmake run at install time, on the files installed under
# $ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}, where CPack stages packages. Every <dir> is relative to that prefix.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/PluginPolicy.cmake")

# qgc_gst_check_installed_licenses(<dir>...)
# Fails the install when a GSTREAMER_GPL_DENYLIST library or plugin landed in one of the <dir>s.
function(qgc_gst_check_installed_licenses)
    set(_gpl_files "")
    foreach(_dir IN LISTS ARGN)
        file(GLOB_RECURSE _files "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/${_dir}/*")
        qgc_gst_gpl_files(_found ${_files})
        list(APPEND _gpl_files ${_found})
    endforeach()
    if(_gpl_files)
        list(REMOVE_DUPLICATES _gpl_files)
        list(JOIN _gpl_files "\n    " _gpl_list)
        message(
            FATAL_ERROR "GStreamer install check: the install ships GPL-licensed GStreamer files, which QGC's LGPL notice does not cover:\n    ${_gpl_list}\n"
                        "Remove them from the plugin allowlist (.github/build-config.json) or find what loads them."
        )
    endif()
endfunction()

# qgc_gst_check_installed_plugins(<dir> <prefix> <extension> <plugin>...)
# Fails the install unless every <plugin>, or an alternate of it (qgc_gst_missing_required), is in <dir> as
# <prefix><plugin>.<extension>.
function(qgc_gst_check_installed_plugins dir prefix extension)
    set(_plugin_dir "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/${dir}")
    file(
        GLOB _installed
        RELATIVE "${_plugin_dir}"
        "${_plugin_dir}/${prefix}*.${extension}"
    )
    list(TRANSFORM _installed REPLACE "^${prefix}(.*)\\.${extension}$" "\\1")
    qgc_gst_missing_required(
        REQUIRED ${ARGN}
        AVAILABLE ${_installed}
        OUT_VAR _missing
    )
    if(_missing)
        list(JOIN _missing ", " _missing)
        message(FATAL_ERROR "GStreamer install verification: missing required plugins in ${dir}: ${_missing} — bundle is missing configured video plugins")
    endif()
    message(STATUS "GStreamer install verification: all required plugins present in ${dir}")
endfunction()

# qgc_gst_add_installed_rpath(<dir> <glob> <rpath>)
# Adds <rpath> to the Mach-O files in <dir> that match <glob> and lack it.
function(qgc_gst_add_installed_rpath dir glob rpath)
    file(
        GLOB _files
        LIST_DIRECTORIES FALSE
        "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/${dir}/${glob}"
    )
    foreach(_file IN LISTS _files)
        execute_process(
            COMMAND otool -l "${_file}"
            OUTPUT_VARIABLE _load_commands
            RESULT_VARIABLE _result
            ERROR_VARIABLE _error
        )
        if(NOT _result EQUAL 0)
            # Without the load commands the rpath would look absent and be added twice.
            message(WARNING "GStreamer: otool -l failed for ${_file} (rc=${_result}): ${_error}; skipping rpath fixup")
            continue()
        endif()
        string(FIND "${_load_commands}" "${rpath}" _position)
        if(NOT _position EQUAL -1)
            continue()
        endif()
        execute_process(
            COMMAND install_name_tool -add_rpath "${rpath}" "${_file}"
            RESULT_VARIABLE _result
            ERROR_VARIABLE _error
        )
        if(NOT _result EQUAL 0)
            message(WARNING "GStreamer: install_name_tool -add_rpath failed for ${_file}: ${_error}")
        endif()
    endforeach()
endfunction()
