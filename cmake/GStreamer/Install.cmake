# Installing the GStreamer runtime a desktop app bundles: the shared machinery (copying plugins, GIO modules and
# helpers; installing only the SDK libraries they and QGC load, _qgc_gst_install_runtime_closure; running the checks of
# InstallChecks.cmake on what was installed, _qgc_gst_install_call) and the
# dispatcher qgc_gst_install_platform_sdk, called from src/VideoManager/GStreamer/CMakeLists.txt after the
# ANDROID/IOS early-return. Each platform's installer is in platform/<platform>.cmake.
# Depends on: Platform.cmake (qgc_gst_platform), Layout.cmake (the Orchestrator's BUNDLED_PLUGINS)
#             and PluginPolicy.cmake (qgc_gst_platform_plugin_attrs, GSTREAMER_BUNDLE_REQUIRED_PLUGINS).

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/Layout.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Platform.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/PluginPolicy.cmake")

# _qgc_gst_regex_escape(<text> <out_var>)
# Sets <out_var> to a regular expression that matches <text> literally.
function(_qgc_gst_regex_escape text out_var)
    string(REGEX REPLACE "([][.+*?^$()|\\\\])" "\\\\\\1" _escaped "${text}")
    set(${out_var}
        "${_escaped}"
        PARENT_SCOPE
    )
endfunction()

# _qgc_gst_install_call(<function> <arg>...)
# Calls <function> of InstallChecks.cmake with the <arg>s when the install runs. Install scripts run with every policy
# unset, which those functions (IN_LIST) cannot use.
function(_qgc_gst_install_call function)
    set(_args "")
    foreach(_arg IN LISTS ARGN)
        string(APPEND _args " [==[${_arg}]==]")
    endforeach()
    install(
        CODE "cmake_policy(PUSH)
cmake_policy(VERSION 3.25)
include([==[${CMAKE_CURRENT_FUNCTION_LIST_DIR}/InstallChecks.cmake]==])
${function}(${_args})
cmake_policy(POP)"
    )
endfunction()

# _qgc_gst_filter_plugin_paths(<prefix> <paths> <out_var> [<name>...])
# Pure (script-testable) name filter: keep only the paths of the plugins or modules <prefix><name>
# (_qgc_gst_plugin_name) where <name> is one of the <name>s, by default GSTREAMER_PLUGINS.
function(_qgc_gst_filter_plugin_paths prefix paths out_var)
    set(_names ${ARGN})
    if(NOT _names)
        set(_names ${GSTREAMER_PLUGINS})
    endif()
    set(_filtered "")
    foreach(_path IN LISTS paths)
        _qgc_gst_plugin_name("${_path}" "${prefix}" _name)
        if(_name IN_LIST _names)
            list(APPEND _filtered "${_path}")
        endif()
    endforeach()
    set(${out_var}
        "${_filtered}"
        PARENT_SCOPE
    )
endfunction()

# qgc_gst_install_plugins(<source_dir> <dest_dir> <prefix> <extension>)
# Installs the GSTREAMER_PLUGINS found as <prefix><name>*.<extension> in <source_dir>. Fails when none match: the glob
# runs at configure time, so the SDK must be complete then. Records the files in QGC_GST_SHIPPED_PLUGINS, which the
# CI boot test of a build tree loads instead of the whole SDK, under that public QGC_ name.
# cmake-lint: disable=C0103
function(qgc_gst_install_plugins source_dir dest_dir prefix extension)
    file(GLOB _plugins "${source_dir}/${prefix}*.${extension}")
    _qgc_gst_filter_plugin_paths("${prefix}" "${_plugins}" _plugins)
    if(NOT _plugins)
        message(FATAL_ERROR "qgc_gst_install_plugins: no requested plugin matches ${source_dir}/${prefix}*.${extension}. " "Re-run cmake configure against a complete SDK.")
    endif()
    _qgc_gst_install_files("${dest_dir}" ${_plugins})
    set(QGC_GST_SHIPPED_PLUGINS
        "${_plugins}"
        CACHE INTERNAL "GStreamer plugin files the package ships"
    )
endfunction()

# qgc_gst_install_gio_modules(<source_dir> <dest_dir> <extension> [<module>...])
# Installs every *.<extension> GIO module in <source_dir>, or only the lib<module>.<extension> ones given.
function(qgc_gst_install_gio_modules source_dir dest_dir extension)
    if(NOT EXISTS "${source_dir}")
        message(WARNING "qgc_gst_install_gio_modules: ${source_dir} does not exist")
        return()
    endif()
    file(GLOB _modules "${source_dir}/*.${extension}")
    if(ARGN)
        _qgc_gst_filter_plugin_paths(lib "${_modules}" _modules ${ARGN})
    endif()
    _qgc_gst_install_files("${dest_dir}" ${_modules})
endfunction()

# _qgc_gst_install_files(<dest_dir> [PROGRAMS] <file>...)
# Installs the <file>s (executables with PROGRAMS) into <dest_dir> and records <dest_dir> for
# the GPL check. While _QGC_GST_RUNTIME_CLOSURE is set (_qgc_gst_install_runtime_closure), the files also
# seed the runtime dependency set the closure installs: each becomes an imported module or executable installed with
# install(IMPORTED_RUNTIME_ARTIFACTS).
# cmake-lint: disable=E1126
function(_qgc_gst_install_files dest_dir)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "PROGRAMS" "" "")
    set(_files ${ARG_UNPARSED_ARGUMENTS})
    if(NOT _files)
        return()
    endif()
    set_property(GLOBAL APPEND PROPERTY _QGC_GST_INSTALL_DIRS "${dest_dir}")
    if(NOT _QGC_GST_RUNTIME_CLOSURE)
        if(ARG_PROGRAMS)
            install(PROGRAMS ${_files} DESTINATION "${dest_dir}")
        else()
            install(FILES ${_files} DESTINATION "${dest_dir}")
        endif()
        return()
    endif()
    foreach(_file IN LISTS _files)
        get_property(_count GLOBAL PROPERTY _QGC_GST_RUNTIME_FILE_COUNT)
        math(EXPR _count "${_count} + 1")
        set_property(GLOBAL PROPERTY _QGC_GST_RUNTIME_FILE_COUNT ${_count})
        set(_target GStreamer::runtime_file_${_count})
        if(ARG_PROGRAMS)
            add_executable(${_target} IMPORTED)
        elseif(_file MATCHES "\\.so$" AND IS_SYMLINK "${_file}")
            # A library's development link stands for the library, which is loaded by its soname, lib<name>.so.<n>.
            add_library(${_target} SHARED IMPORTED)
            file(GLOB _soname "${_file}.*")
            list(FILTER _soname INCLUDE REGEX "\\.so\\.[0-9]+$")
            cmake_path(GET _soname FILENAME _soname)
            set_target_properties(
                ${_target}
                PROPERTIES
                    IMPORTED_SONAME "${_soname}"
            )
            file(REAL_PATH "${_file}" _file)
        else()
            add_library(${_target} MODULE IMPORTED)
        endif()
        set_target_properties(
            ${_target}
            PROPERTIES
                IMPORTED_LOCATION "${_file}"
        )
        install(
            IMPORTED_RUNTIME_ARTIFACTS
            ${_target}
            RUNTIME_DEPENDENCY_SET
            qgc_gstreamer
            RUNTIME
            DESTINATION
            "${dest_dir}"
            LIBRARY
            DESTINATION
            "${dest_dir}"
        )
    endforeach()
endfunction()

# _qgc_gst_linked_sdk_libraries(<out_var>)
# Sets <out_var> to the SDK's shared libraries QGC links through GStreamer::GStreamer: the .dylib files on macOS, the .so
# development links on Linux, and on Windows the <name>[-<n>].dll in <root>/bin of each <name>.lib import library.
function(_qgc_gst_linked_sdk_libraries out_var)
    qgc_gst_layout_get(ROOT_DIR _gst_root)
    _qgc_gst_link_closure(_items GStreamer::GStreamer)
    set(_libraries "")
    foreach(_item IN LISTS _items)
        cmake_path(IS_PREFIX _gst_root "${_item}" NORMALIZE _in_sdk)
        if(NOT IS_ABSOLUTE "${_item}" OR NOT _in_sdk)
            continue()
        endif()
        if(_item MATCHES "\\.(dylib|so)$")
            list(APPEND _libraries "${_item}")
        elseif(_item MATCHES "\\.lib$")
            cmake_path(GET _item STEM _stem)
            file(GLOB _dlls "${_gst_root}/bin/${_stem}*.dll")
            _qgc_gst_regex_escape("${_stem}" _stem_re)
            list(FILTER _dlls INCLUDE REGEX "/${_stem_re}(-[0-9]+)?\\.dll$")
            list(APPEND _libraries ${_dlls})
        endif()
    endforeach()
    list(REMOVE_DUPLICATES _libraries)
    set(${out_var}
        "${_libraries}"
        PARENT_SCOPE
    )
endfunction()

# _qgc_gst_begin_runtime_closure()
# Makes the files the caller installs from here on with _qgc_gst_install_files seed the runtime dependency set
# qgc_gstreamer that _qgc_gst_install_runtime_closure installs.
# cmake-lint: disable=C0103
macro(_qgc_gst_begin_runtime_closure)
    set(_QGC_GST_RUNTIME_CLOSURE ON)
endmacro()

# _qgc_gst_install_runtime_closure(<library_dest>)
# Installs into <library_dest> the libraries of the SDK at GStreamer_ROOT_DIR that the seeds installed since
# _qgc_gst_begin_runtime_closure() and the SDK libraries QGC links load, directly or not, instead of every library the
# SDK ships (which include unused codecs, some GPL), and ends the closure in the caller. Libraries loaded with dlopen,
# such as libproxy's backends, must be installed as seeds themselves.
function(_qgc_gst_install_runtime_closure library_dest)
    qgc_gst_layout_get(ROOT_DIR _gst_root)
    qgc_gst_layout_get(LIB_PATH _gst_lib_path)
    _qgc_gst_linked_sdk_libraries(_qgc_gst_linked)
    _qgc_gst_install_files("${library_dest}" ${_qgc_gst_linked})
    set_property(GLOBAL APPEND PROPERTY _QGC_GST_INSTALL_DIRS "${library_dest}")
    set(_QGC_GST_RUNTIME_CLOSURE
        OFF
        PARENT_SCOPE
    )
    _qgc_gst_regex_escape("${_gst_root}" _qgc_gst_root_re)
    if(WIN32)
        # DLL lookups also see the lowercased path.
        string(TOLOWER "${_qgc_gst_root_re}" _qgc_gst_root_lower_re)
        set(_qgc_gst_include_res "^${_qgc_gst_root_re}/" "^${_qgc_gst_root_lower_re}/")
    else()
        set(_qgc_gst_include_res "^${_qgc_gst_root_re}/")
    endif()
    # The system's libraries resolve outside the SDK and are excluded; API sets, the MSVC runtime (installed by
    # InstallRequiredSystemLibraries) and macOS system libraries in the dyld cache may not resolve at all.
    # libproxy keeps the backend library its own library links (pxbackend) in lib/libproxy. On macOS that directory is
    # part of the name it is loaded by, @rpath/libproxy/<backend>, so the installer bundles it there itself
    # (platform/MacOS.cmake) and it is left out here.
    install(
        RUNTIME_DEPENDENCY_SET
        qgc_gstreamer
        DIRECTORIES
        "${_gst_root}/bin"
        "${_gst_lib_path}"
        "${_gst_lib_path}/libproxy"
        PRE_EXCLUDE_REGEXES
        "^api-ms-"
        "^ext-ms-"
        "^(vcruntime|msvcp|concrt|ucrtbase)"
        "^/usr/lib/"
        "^/System/"
        "^@rpath/libproxy/"
        POST_INCLUDE_REGEXES
        ${_qgc_gst_include_res}
        POST_EXCLUDE_REGEXES
        ".*"
        RUNTIME
        DESTINATION
        "${library_dest}"
        LIBRARY
        DESTINATION
        "${library_dest}"
        FRAMEWORK
        DESTINATION
        "${library_dest}"
    )
endfunction()

# The per-platform installers, qgc_gst_install_<platform>_sdk in platform/<platform>.cmake, are called as
# <helper>(<app_name> <plugin_dest_out>): each sets <plugin_dest_out> to the install-prefix-relative directory it
# installs the plugins to, using the shared helpers above and the SDK layout discovery recorded (qgc_gst_layout_get).

# Installs the LGPL text and notice the Orchestrator wrote (the layout's NOTICE_DIR) into <dest>.
function(_qgc_gst_install_notice dest)
    qgc_gst_layout_get(NOTICE_DIR _notice_dir)
    if(_notice_dir)
        install(FILES "${_notice_dir}/NOTICE.txt" "${_notice_dir}/LGPL-2.1.txt" DESTINATION "${dest}")
    endif()
endfunction()

# Top-level dispatcher — call this from CMakeLists.txt after the ANDROID/IOS guard (mobile platforms link their plugins
# statically and have no install helper). Runs the platform's qgc_gst_install_<platform>_sdk.
# <app_name> is CMAKE_PROJECT_NAME in the caller.
# qgc_gst_install_platform_sdk(<app_name> [REQUIRED_PLUGINS <names…>])
# REQUIRED_PLUGINS: list of plugin basenames (no platform prefix or extension) to
# verify exist post-install; default is the minimum needed to run any pipeline,
# extended with every configured plugin present in the SDK at configure time.
function(qgc_gst_install_platform_sdk app_name)
    if(NOT app_name)
        message(FATAL_ERROR "qgc_gst_install_platform_sdk: app_name is required")
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "REQUIRED_PLUGINS")
    _qgc_gst_check_args(qgc_gst_install_platform_sdk)
    qgc_gst_platform(_gips_platform)
    if(NOT ARG_REQUIRED_PLUGINS)
        list(APPEND ARG_REQUIRED_PLUGINS ${GSTREAMER_BUNDLE_REQUIRED_PLUGINS})
    endif()

    # Extend verification beyond the structural floor to every configured plugin the SDK had at configure time (the
    # Orchestrator's BUNDLED_PLUGINS), so an install-filter drop fails loudly.
    qgc_gst_layout_get(BUNDLED_PLUGINS _gips_bundled_plugins)
    list(APPEND ARG_REQUIRED_PLUGINS ${_gips_bundled_plugins})
    list(REMOVE_DUPLICATES ARG_REQUIRED_PLUGINS)

    cmake_language(CALL qgc_gst_install_${_gips_platform}_sdk "${app_name}" _verify_dest)
    get_property(_dirs GLOBAL PROPERTY _QGC_GST_INSTALL_DIRS)
    list(REMOVE_DUPLICATES _dirs)
    _qgc_gst_install_call(qgc_gst_check_installed_licenses ${_dirs})
    qgc_gst_platform_plugin_attrs(_ext _prefix)
    _qgc_gst_install_call(qgc_gst_check_installed_plugins "${_verify_dest}" "${_prefix}" "${_ext}" ${ARG_REQUIRED_PLUGINS})
endfunction()
