# The GStreamer layout store: what the Orchestrator and discovery resolved, as GLOBAL properties
# QGC_GST_LAYOUT_<KEY> that every directory, the install rules and script-mode tests read through qgc_gst_layout_get.
# Discovery records the SDK it resolved: ROOT_DIR, LIB_PATH, PLUGIN_PATH, INCLUDE_PATH, PLUGIN_SCANNER_PATH and
# GIO_MODULE_PATH (qgc_gst_resolve_layout), AUTO_DOWNLOADED when it downloaded it, on iOS XCFRAMEWORK_LIB and
# IOS_CA_BUNDLE, and on Linux, for a GStreamer_ROOT_DIR, PKGCONFIG_DIRS, the directories of its .pc files.
# Orchestrator.cmake adds NOTICE_DIR and BUNDLED_PLUGINS, the requested plugins that the build ships.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/Platform.cmake")

# qgc_gst_layout_get(<key> <out_var>)
# Sets <out_var> to the layout's <key>, or "" when it was never set.
function(qgc_gst_layout_get key out_var)
    get_property(_value GLOBAL PROPERTY "QGC_GST_LAYOUT_${key}")
    set(${out_var}
        "${_value}"
        PARENT_SCOPE
    )
endfunction()

# qgc_gst_layout_set(<key> <value>)
# Sets the layout's <key>, also in script mode.
function(qgc_gst_layout_set key value)
    set_property(GLOBAL PROPERTY "QGC_GST_LAYOUT_${key}" "${value}")
endfunction()

# qgc_gst_resolve_layout(SDK_ROOT <root> [LIB_PATH <dir>] [PLUGIN_PATH <dir>] [INCLUDE_PATH <dir>]
#                        [PLUGIN_SCANNER_PATH <dir>] [GIO_MODULE_PATH <dir>])
# Records the SDK at <root>, normalized, in the layout store: ROOT_DIR and its directories, each defaulting to the SDK
# directory layout: LIB_PATH (<root>/lib), PLUGIN_PATH (<lib>/gstreamer-1.0), INCLUDE_PATH (<root>/include),
# PLUGIN_SCANNER_PATH (<root>/libexec/gstreamer-1.0) and GIO_MODULE_PATH (<lib>/gio/modules). Fails configure when the
# root, library, plugin or include directory does not exist.
# cmake-lint: disable=C0103
function(qgc_gst_resolve_layout)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "SDK_ROOT;LIB_PATH;PLUGIN_PATH;INCLUDE_PATH;PLUGIN_SCANNER_PATH;GIO_MODULE_PATH" "")
    _qgc_gst_check_args(qgc_gst_resolve_layout SDK_ROOT)

    cmake_path(SET _root NORMALIZE "${ARG_SDK_ROOT}")
    if(NOT ARG_LIB_PATH)
        set(ARG_LIB_PATH "${_root}/lib")
    endif()
    foreach(
        _default IN ITEMS "PLUGIN_PATH|${ARG_LIB_PATH}/gstreamer-1.0" "INCLUDE_PATH|${_root}/include" "PLUGIN_SCANNER_PATH|${_root}/libexec/gstreamer-1.0"
                          "GIO_MODULE_PATH|${ARG_LIB_PATH}/gio/modules"
    )
        _qgc_gst_split_record("${_default}" _key _value)
        if(NOT ARG_${_key})
            set(ARG_${_key} "${_value}")
        endif()
    endforeach()
    foreach(_path IN ITEMS "${_root}" "${ARG_LIB_PATH}" "${ARG_PLUGIN_PATH}" "${ARG_INCLUDE_PATH}")
        if(NOT EXISTS "${_path}")
            message(FATAL_ERROR "GStreamer: SDK path does not exist: ${_path}\n" "Check the installation or set GStreamer_ROOT_DIR.")
        endif()
    endforeach()
    qgc_gst_layout_set(ROOT_DIR "${_root}")
    foreach(_key IN ITEMS LIB_PATH PLUGIN_PATH INCLUDE_PATH PLUGIN_SCANNER_PATH GIO_MODULE_PATH)
        qgc_gst_layout_set(${_key} "${ARG_${_key}}")
    endforeach()
endfunction()
