cmake_minimum_required(VERSION 3.25)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/..")
include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")
include(PkgConfig)

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_sep ";")
else()
    set(_sep ":")
endif()

set(ENV{PKG_CONFIG_PATH} "/system/lib/pkgconfig")
set(ENV{PKG_CONFIG_LIBDIR} "")
qgc_gst_apply_pkgconfig_env(MODE SDK LIBDIR "/sdk/lib/pkgconfig" "/sdk/lib/gstreamer-1.0/pkgconfig")
qgc_test_assert_streq("SDK clears PATH" "" "$ENV{PKG_CONFIG_PATH}")
qgc_test_assert_streq("SDK sets LIBDIR" "/sdk/lib/pkgconfig${_sep}/sdk/lib/gstreamer-1.0/pkgconfig" "$ENV{PKG_CONFIG_LIBDIR}")
qgc_test_assert_streq("SDK ignores CMAKE_PREFIX_PATH" OFF "${PKG_CONFIG_USE_CMAKE_PREFIX_PATH}")
qgc_test_pass("SDK mode")

set(ENV{PKG_CONFIG} "")
unset(PKG_CONFIG_EXECUTABLE CACHE)
qgc_gst_apply_pkgconfig_env(
    MODE SDK
    PKG_CONFIG_EXE "/opt/sdk/bin/pkg-config"
    LIBDIR "/sdk/lib/pkgconfig"
)
qgc_test_assert_streq("PKG_CONFIG_EXECUTABLE" "/opt/sdk/bin/pkg-config" "${PKG_CONFIG_EXECUTABLE}")
qgc_test_assert_streq("PKG_CONFIG_EXECUTABLE not cached" "" "$CACHE{PKG_CONFIG_EXECUTABLE}")
qgc_test_assert_streq("PKG_CONFIG env untouched" "" "$ENV{PKG_CONFIG}")
qgc_test_pass("PKG_CONFIG_EXE forwarding")

set(ENV{PKG_CONFIG_PATH} "/system/lib/pkgconfig")
set(ENV{PKG_CONFIG_LIBDIR} "")
qgc_gst_apply_pkgconfig_env(MODE SYSTEM_AUGMENT LIBDIR "/usr/lib/x86_64-linux-gnu/pkgconfig")
qgc_test_assert_streq("SYSTEM_AUGMENT prepends" "/usr/lib/x86_64-linux-gnu/pkgconfig${_sep}/system/lib/pkgconfig" "$ENV{PKG_CONFIG_PATH}")
qgc_gst_apply_pkgconfig_env(MODE SYSTEM_AUGMENT LIBDIR "/usr/lib/x86_64-linux-gnu/pkgconfig")
qgc_test_assert_streq("SYSTEM_AUGMENT is idempotent" "/usr/lib/x86_64-linux-gnu/pkgconfig${_sep}/system/lib/pkgconfig" "$ENV{PKG_CONFIG_PATH}")
qgc_test_pass("SYSTEM_AUGMENT prepend")

set(ENV{PKG_CONFIG_PATH} "")
qgc_gst_apply_pkgconfig_env(MODE SYSTEM_AUGMENT LIBDIR "/sdk/lib/pkgconfig")
qgc_test_assert_streq("SYSTEM_AUGMENT empty path" "/sdk/lib/pkgconfig" "$ENV{PKG_CONFIG_PATH}")
qgc_test_pass("SYSTEM_AUGMENT empty path")

set(PKG_CONFIG_ARGN "--static")
qgc_gst_apply_pkgconfig_env(
    MODE SDK
    LIBDIR "/sdk/lib/pkgconfig"
    DONT_DEFINE_PREFIX
)
qgc_test_assert_in_list("ARGN gained --dont-define-prefix" "--dont-define-prefix" PKG_CONFIG_ARGN)
qgc_test_assert_in_list("ARGN preserved --static" "--static" PKG_CONFIG_ARGN)
list(LENGTH PKG_CONFIG_ARGN _n_after_first)
qgc_test_assert_streq("ARGN length after first call" "2" "${_n_after_first}")

qgc_gst_apply_pkgconfig_env(
    MODE SDK
    LIBDIR "/sdk/lib/pkgconfig"
    DONT_DEFINE_PREFIX
)
list(LENGTH PKG_CONFIG_ARGN _n_after_second)
qgc_test_assert_streq("ARGN idempotent" "2" "${_n_after_second}")
qgc_test_pass("DONT_DEFINE_PREFIX idempotent")

# Restoring brings back the environment from before the first change; the first case ran with
# PKG_CONFIG_PATH=/system/lib/pkgconfig and an unset PKG_CONFIG_LIBDIR.
qgc_gst_restore_pkgconfig_env()
qgc_test_assert_streq("restored PATH" "/system/lib/pkgconfig" "$ENV{PKG_CONFIG_PATH}")
if(DEFINED ENV{PKG_CONFIG_LIBDIR})
    message(FATAL_ERROR "ASSERT [restored LIBDIR]: expected unset, got '$ENV{PKG_CONFIG_LIBDIR}'")
endif()
qgc_test_pass("environment restored")

set(ENV{PKG_CONFIG_PATH} "")
set(ENV{PKG_CONFIG_LIBDIR} "")
set(ENV{PKG_CONFIG} "")

# With no pkg-config on the host, macOS uses the program of the tools environment's pkgconf package, and also when PATH
# leads to that package's launcher.
# Python3_EXECUTABLE is FindPython3's name, and cmakelang 0.6.13 does not recognize file(CHMOD).
# cmake-lint: disable=C0103,E1126
if(NOT CMAKE_HOST_WIN32)
    qgc_test_sandbox(_sandbox apple-pkg-config)
    set(Python3_EXECUTABLE "${_sandbox}/venv/bin/python")
    file(WRITE "${Python3_EXECUTABLE}" "#!/bin/sh\necho /site-packages/pkgconf\n")
    file(WRITE "${_sandbox}/venv/bin/pkgconf" "#!/bin/sh\n")
    file(
        CHMOD
        "${Python3_EXECUTABLE}"
        "${_sandbox}/venv/bin/pkgconf"
        PERMISSIONS
        OWNER_READ
        OWNER_WRITE
        OWNER_EXECUTE
    )
    set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH OFF)
    foreach(_path IN ITEMS "${_sandbox}/empty" "${_sandbox}/venv/bin")
        set(ENV{PATH} "${_path}")
        unset(_found CACHE)
        _qgc_gst_find_apple_pkg_config(_found)
        qgc_test_assert_streq("pkgconf with PATH=${_path}" "/site-packages/pkgconf" "${_found}")
    endforeach()
    qgc_test_pass("macOS pkgconf fallback")
endif()
