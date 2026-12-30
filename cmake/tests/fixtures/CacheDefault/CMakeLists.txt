cmake_minimum_required(VERSION 3.28)

list(APPEND CMAKE_MODULE_PATH "${QGC_MODULE_DIR}" "${QGC_MODULE_DIR}/modules")
# As QGC's CMakeLists.txt does: before project(), and with a custom build's overrides after the defaults.
include(CustomOptions)
if(DEFINED QGC_TEST_OVERLAY)
    set(QGC_QT_MINIMUM_VERSION
        "${QGC_TEST_OVERLAY}"
        CACHE STRING "Overlay value" FORCE
    )
endif()
qgc_set_config_default(CMAKE_OSX_DEPLOYMENT_TARGET QGC_CONFIG_MACOS_DEPLOYMENT_TARGET "macOS minimum deployment target")
if(DEFINED QGC_TEST_NORMAL)
    set(QGC_TEST_VALUE "${QGC_TEST_NORMAL}")
endif()
qgc_set_cache_default(QGC_TEST_VALUE "${QGC_TEST_DEFAULT}" "A tracked value" PREVIOUS "legacy")

project(QGCCacheDefault NONE)

string(REPLACE "," ";" _variables "${QGC_TEST_VARIABLES}")
set(_values "")
foreach(_var IN LISTS _variables)
    string(APPEND _values "${${_var}}|")
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/values.txt" "${_values}")
