# Unified pkg-config env management for GStreamer discovery — single mutator
# for PKG_CONFIG_PATH / PKG_CONFIG_LIBDIR / --dont-define-prefix, used by the
# platform discovery functions: platform/Linux.cmake (system-augment) and
# platform/{Windows,MacOS,Android}.cmake (SDK lock-in) — and the pkg-config
# lookup of macOS hosts (_qgc_gst_find_apple_pkg_config).
#
# The pkg-config state discovery derives is scoped to the GStreamer subtree, whose
# later probes (HwBuffers' gstreamer-d3d*-1.0) need the same SDK view:
# PKG_CONFIG_EXECUTABLE, PKG_CONFIG_USE_CMAKE_PREFIX_PATH and the derived PKG_CONFIG_ARGN flags are normal variables of
# the calling directory, never written to the cache, and the environment is restored
# by qgc_gst_restore_pkgconfig_env once that subtree is configured.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/Layout.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Platform.cmake")

# _qgc_gst_save_pkgconfig_env()
# Records the PKG_CONFIG_PATH / PKG_CONFIG_LIBDIR environment before discovery first changes it.
function(_qgc_gst_save_pkgconfig_env)
    get_property(_saved GLOBAL PROPERTY _QGC_GST_PKG_CONFIG_ENV_SAVED)
    if(_saved)
        return()
    endif()
    foreach(_name IN ITEMS PKG_CONFIG_PATH PKG_CONFIG_LIBDIR)
        if(DEFINED ENV{${_name}})
            set_property(GLOBAL PROPERTY _QGC_GST_SAVED_${_name} "$ENV{${_name}}")
        else()
            set_property(GLOBAL PROPERTY _QGC_GST_SAVED_${_name} "<unset>")
        endif()
    endforeach()
    set_property(GLOBAL PROPERTY _QGC_GST_PKG_CONFIG_ENV_SAVED TRUE)
endfunction()

# qgc_gst_apply_pkgconfig_env(
#     MODE <SDK|SYSTEM_AUGMENT>
#     LIBDIR <dir>...                 # one or more pkgconfig dirs (semicolon list)
#     [PKG_CONFIG_EXE <path>]         # optional explicit pkg-config binary (PKG_CONFIG_EXECUTABLE)
#     [DONT_DEFINE_PREFIX]            # appends --dont-define-prefix to PKG_CONFIG_ARGN
# )
#
# MODE SDK             — lock pkg-config to the SDK: PKG_CONFIG_LIBDIR=<libdirs>,
#                        PKG_CONFIG_PATH cleared, and PKG_CONFIG_USE_CMAKE_PREFIX_PATH OFF so that
#                        FindPkgConfig does not put another GStreamer from CMAKE_PREFIX_PATH (vcpkg,
#                        Homebrew) ahead of the SDK. System .pc files invisible.
# MODE SYSTEM_AUGMENT  — prepend <libdirs> to PKG_CONFIG_PATH so SDK .pc files
#                        win but system glib/gobject .pc files stay discoverable.
#                        Used for a Linux GStreamer_ROOT_DIR (platform/Linux.cmake).
# PKG_CONFIG_EXECUTABLE / PKG_CONFIG_ARGN / PKG_CONFIG_USE_CMAKE_PREFIX_PATH are set as normal variables in the caller's
# scope.
# cmakelang reads set(ENV{<name>}) as a variable name.
# cmake-lint: disable=C0103
function(qgc_gst_apply_pkgconfig_env)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "DONT_DEFINE_PREFIX" "MODE;PKG_CONFIG_EXE" "LIBDIR")
    _qgc_gst_check_args(qgc_gst_apply_pkgconfig_env MODE LIBDIR)

    _qgc_gst_save_pkgconfig_env()
    if(ARG_PKG_CONFIG_EXE)
        set(PKG_CONFIG_EXECUTABLE
            "${ARG_PKG_CONFIG_EXE}"
            PARENT_SCOPE
        )
    endif()

    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        set(_sep ";")
    else()
        set(_sep ":")
    endif()
    string(REPLACE ";" "${_sep}" _libdir_str "${ARG_LIBDIR}")

    if(ARG_MODE STREQUAL "SDK")
        set(ENV{PKG_CONFIG_PATH} "")
        set(ENV{PKG_CONFIG_LIBDIR} "${_libdir_str}")
        set(PKG_CONFIG_USE_CMAKE_PREFIX_PATH
            OFF
            PARENT_SCOPE
        )
    elseif(ARG_MODE STREQUAL "SYSTEM_AUGMENT")
        set(_pkg_config_paths ${ARG_LIBDIR})
        if(DEFINED ENV{PKG_CONFIG_PATH} AND NOT "$ENV{PKG_CONFIG_PATH}" STREQUAL "")
            string(REPLACE "${_sep}" ";" _existing_pkg_config_paths "$ENV{PKG_CONFIG_PATH}")
            list(APPEND _pkg_config_paths ${_existing_pkg_config_paths})
        endif()
        list(REMOVE_DUPLICATES _pkg_config_paths)
        string(REPLACE ";" "${_sep}" _pkg_config_path "${_pkg_config_paths}")
        set(ENV{PKG_CONFIG_PATH} "${_pkg_config_path}")
    else()
        message(FATAL_ERROR "qgc_gst_apply_pkgconfig_env: invalid MODE='${ARG_MODE}' (expected SDK or SYSTEM_AUGMENT)")
    endif()

    if(ARG_DONT_DEFINE_PREFIX AND NOT "--dont-define-prefix" IN_LIST PKG_CONFIG_ARGN)
        list(APPEND PKG_CONFIG_ARGN --dont-define-prefix)
        set(PKG_CONFIG_ARGN
            "${PKG_CONFIG_ARGN}"
            PARENT_SCOPE
        )
    endif()
endfunction()

# _qgc_gst_foreign_module_dir(<module> <out_var>)
# For a GStreamer <module> ("gstreamer-...", with or without a version) that pkg-config found: sets <out_var> to the
# directory of its .pc file when that is none of the SDK's (the layout's PKGCONFIG_DIRS), so the module is part of
# another GStreamer. Empty otherwise: the module is the SDK's, discovery named no directories (a locked SDK, where
# pkg-config sees nothing else, or the system's GStreamer), or the module is not GStreamer's.
function(_qgc_gst_foreign_module_dir module out_var)
    set(${out_var}
        ""
        PARENT_SCOPE
    )
    qgc_gst_layout_get(PKGCONFIG_DIRS _sdk_dirs)
    string(REGEX REPLACE "[<>=].*$" "" _name "${module}")
    if(NOT _sdk_dirs OR NOT _name MATCHES "^gstreamer-")
        return()
    endif()
    pkg_get_variable(_module_dir "${_name}" pcfiledir)
    if(NOT _module_dir)
        return()
    endif()
    get_filename_component(_real_module_dir "${_module_dir}" REALPATH)
    foreach(_sdk_dir IN LISTS _sdk_dirs)
        get_filename_component(_sdk_dir "${_sdk_dir}" REALPATH)
        if(_real_module_dir STREQUAL _sdk_dir)
            return()
        endif()
    endforeach()
    set(${out_var}
        "${_module_dir}"
        PARENT_SCOPE
    )
endfunction()

# qgc_gst_restore_pkgconfig_env()
# Restores the PKG_CONFIG_PATH / PKG_CONFIG_LIBDIR environment qgc_gst_apply_pkgconfig_env found.
# cmakelang reads set(ENV{<name>}) as a variable name.
# cmake-lint: disable=C0103
function(qgc_gst_restore_pkgconfig_env)
    get_property(_saved GLOBAL PROPERTY _QGC_GST_PKG_CONFIG_ENV_SAVED)
    if(NOT _saved)
        return()
    endif()
    foreach(_name IN ITEMS PKG_CONFIG_PATH PKG_CONFIG_LIBDIR)
        get_property(_value GLOBAL PROPERTY _QGC_GST_SAVED_${_name})
        if(_value STREQUAL "<unset>")
            unset(ENV{${_name}})
        else()
            set(ENV{${_name}} "${_value}")
        endif()
    endforeach()
    set_property(GLOBAL PROPERTY _QGC_GST_PKG_CONFIG_ENV_SAVED FALSE)
endfunction()

# Sets the cache entry <out_var> to a pkg-config executable; an existing entry is kept. Homebrew's comes first, then one
# on PATH, then the tools environment's pkgconf package, which every macOS host has.
function(_qgc_gst_find_apple_pkg_config out_var)
    if(DEFINED CACHE{${out_var}} AND EXISTS "$CACHE{${out_var}}")
        return()
    endif()
    find_program(
        _qgc_pkg_config
        NAMES pkg-config pkgconf
        PATHS /opt/homebrew/bin /usr/local/bin
        NO_DEFAULT_PATH
    )
    if(NOT _qgc_pkg_config)
        find_program(_qgc_pkg_config NAMES pkg-config pkgconf)
    endif()
    # With the environment activated PATH leads to the package's Python launcher, which warns on stderr when
    # PKG_CONFIG_PATH is unset, so take the program behind it.
    get_filename_component(_python_dir "${Python3_EXECUTABLE}" DIRECTORY)
    cmake_path(IS_PREFIX _python_dir "${_qgc_pkg_config}" NORMALIZE _is_launcher)
    if(NOT _qgc_pkg_config OR (_python_dir AND _is_launcher))
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" -c "import pkgconf; print(pkgconf.get_executable())"
            OUTPUT_VARIABLE _qgc_pkg_config
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        )
    endif()
    if(NOT _qgc_pkg_config)
        message(FATAL_ERROR "Could not find pkg-config. Restore the tools environment's with:\n" "uv run --no-project --project tools python tools/setup/install_python.py scripts")
    endif()
    set(${out_var}
        "${_qgc_pkg_config}"
        CACHE FILEPATH "pkg-config executable" FORCE
    )
    unset(_qgc_pkg_config CACHE)
endfunction()
