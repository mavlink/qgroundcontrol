cmake_minimum_required(VERSION 3.25)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/..")
include("${CMAKE_CURRENT_LIST_DIR}/../../tests/_assert.cmake")
include(Install)

set(GSTREAMER_PLUGINS video coreelements)

set(_paths /sdk/libgstvideo.so /sdk/libgstvideoconvert.so /sdk/libgstcoreelements.so /sdk/libgstbadplugin.so /sdk/libgstvideo_foo.so)
_qgc_gst_filter_plugin_paths("libgst" "${_paths}" _kept)

qgc_test_assert_in_list("keeps exact video" "/sdk/libgstvideo.so" _kept)
qgc_test_assert_in_list("keeps coreelements" "/sdk/libgstcoreelements.so" _kept)
qgc_test_assert_not_in_list("rejects videoconvert (boundary)" "/sdk/libgstvideoconvert.so" _kept)
qgc_test_assert_not_in_list("rejects video_foo (boundary)" "/sdk/libgstvideo_foo.so" _kept)
qgc_test_assert_not_in_list("rejects non-allowlisted" "/sdk/libgstbadplugin.so" _kept)

# Explicit names (the Linux GIO module allowlist) replace GSTREAMER_PLUGINS.
set(_modules /sdk/libgiognutls.so /sdk/libgvfsdbus.so /sdk/libdconfsettings.so /sdk/libgioremote-volume-monitor.so)
_qgc_gst_filter_plugin_paths("lib" "${_modules}" _kept giognutls dconfsettings)
qgc_test_assert_streq("explicit names" "/sdk/libgiognutls.so;/sdk/libdconfsettings.so" "${_kept}")
qgc_test_pass("filter_plugin_paths boundary")
