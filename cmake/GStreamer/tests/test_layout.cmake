cmake_minimum_required(VERSION 3.25)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/..")
include("${CMAKE_CURRENT_LIST_DIR}/../../tests/_assert.cmake")
include(Layout)

qgc_test_sandbox(_sandbox qgc_layout_test_sandbox)

# Resolves the layout of <args>... and checks the "<key>|<path>" <expected> entries.
function(_qgc_test_layout label expected)
    qgc_gst_resolve_layout(${ARGN})
    foreach(_entry IN LISTS expected)
        qgc_test_split("${_entry}" _key _path)
        qgc_gst_layout_get(${_key} _value)
        qgc_test_assert_streq("${label}: ${_key}" "${_path}" "${_value}")
    endforeach()
    qgc_test_pass("${label}")
endfunction()

# The layout store works in script mode too: a key reads back as set, and as "" before it is.
qgc_gst_layout_get(NEVER_SET _none)
qgc_test_assert_streq("unset key" "" "${_none}")
qgc_gst_layout_set(FOO bar)
qgc_gst_layout_get(FOO _foo)
qgc_test_assert_streq("set key" "bar" "${_foo}")
qgc_test_pass("layout store in script mode")

set(_flat "${_sandbox}/flat-sdk")
file(MAKE_DIRECTORY "${_flat}/lib/gstreamer-1.0" "${_flat}/include")
set(_expected "ROOT_DIR|${_flat}" "LIB_PATH|${_flat}/lib" "PLUGIN_PATH|${_flat}/lib/gstreamer-1.0" "INCLUDE_PATH|${_flat}/include"
              "PLUGIN_SCANNER_PATH|${_flat}/libexec/gstreamer-1.0" "GIO_MODULE_PATH|${_flat}/lib/gio/modules"
)
_qgc_test_layout("defaults" "${_expected}" SDK_ROOT "${_flat}/../flat-sdk")

set(_multi "${_sandbox}/flat-multi")
set(_multi_lib "${_multi}/lib/x86_64-linux-gnu")
file(MAKE_DIRECTORY "${_multi_lib}/gstreamer-1.0" "${_multi}/include")
_qgc_test_layout("LIB_PATH override" "LIB_PATH|${_multi_lib};PLUGIN_PATH|${_multi_lib}/gstreamer-1.0" SDK_ROOT "${_multi}" LIB_PATH "${_multi_lib}")

# A root is one path even when it contains the POSIX path-list separator.
if(NOT CMAKE_HOST_WIN32)
    set(_colon "${_sandbox}/flat:sdk")
    file(MAKE_DIRECTORY "${_colon}/lib/gstreamer-1.0" "${_colon}/include")
    _qgc_test_layout("root with ':'" "LIB_PATH|${_colon}/lib" SDK_ROOT "${_colon}")
endif()
