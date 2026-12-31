cmake_minimum_required(VERSION 3.25)

project(QGCIncrementalBuild LANGUAGES CXX)

if(NOT QGC_MODULE_DIR)
    message(FATAL_ERROR "QGC_MODULE_DIR is required")
endif()

option(QGC_VERBOSE_CONFIGURE "Decides only what a configure prints" OFF)
# Breaks what the check looks at: "stale" runs a command in every build, "configure" writes a header on every configure, and
# "include" compiles Library.cc a second time.
set(FAULT
    ""
    CACHE STRING "Fault to add"
)

find_package(Qt6 REQUIRED COMPONENTS Core)
set(CMAKE_CXX_STANDARD 20)
set(QGC_ENABLE_WERROR OFF)
include("${QGC_MODULE_DIR}/TargetPolicy.cmake")
include("${QGC_MODULE_DIR}/Helpers.cmake")

set(_generated "#pragma once\nconstexpr int generated = 1;\n")
_qgc_write_if_changed("${CMAKE_CURRENT_BINARY_DIR}/Configured.h" "${_generated}")
if(FAULT STREQUAL "configure")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/Configured.h" "${_generated}")
endif()

# The generated registration needs its per-file compiler option even after copying.
set(_registration "${CMAKE_CURRENT_BINARY_DIR}/library_qmltyperegistrations.cpp")
_qgc_write_if_changed("${_registration}" "int registration() { return REGISTRATION_VALUE; }\n")
set_property(SOURCE "${_registration}" PROPERTY COMPILE_OPTIONS -DREGISTRATION_VALUE=1)
add_library(Library STATIC Library.cc Object.h "${_registration}")
qgc_optimize_qml_registration(Library)
set_target_properties(
    Library
    PROPERTIES
        AUTOMOC ON
)
target_link_libraries(Library PUBLIC Qt6::Core)
target_include_directories(Library PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

add_library(Unrelated STATIC Unrelated.cc)

add_executable(${PROJECT_NAME} main.cc)
target_link_libraries(
    ${PROJECT_NAME}
    PRIVATE
        Library
        Unrelated
)

if(FAULT STREQUAL "stale")
    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/never-written"
        COMMAND "${CMAKE_COMMAND}" -E true
        COMMENT "Declaring an output that this command does not write"
        VERBATIM
    )
    target_sources(
        Unrelated
        PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/never-written"
    )
elseif(FAULT STREQUAL "include")
    target_compile_definitions(Unrelated PRIVATE INCLUDE_LIBRARY_SOURCE)
    target_include_directories(Unrelated PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
endif()

qgc_configure_local_targets()
