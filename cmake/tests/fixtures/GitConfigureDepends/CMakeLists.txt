cmake_minimum_required(VERSION 3.25)

project(QGCGitConfigureDepends LANGUAGES NONE)

if(NOT QGC_MODULE_DIR)
    message(FATAL_ERROR "QGC_MODULE_DIR is required")
endif()

include("${QGC_MODULE_DIR}/modules/Git.cmake")
include("${QGC_MODULE_DIR}/install/RevisionFile.cmake")
qgc_configure_revision_file("${QGC_MODULE_DIR}/install/CPack/PackageRelease.cmake.in" "${CMAKE_BINARY_DIR}/release.cmake" QGC_APP_VERSION_DEV QGC_GIT_HASH)
add_custom_target(
    version ALL
    DEPENDS "${CMAKE_BINARY_DIR}/qgc_version.cc"
    COMMENT "Checking the generated application version"
)
qgc_add_version_source(version)

get_property(
    _depends
    DIRECTORY
    PROPERTY CMAKE_CONFIGURE_DEPENDS
)
file(WRITE "${CMAKE_BINARY_DIR}/configure-depends.txt" "${_depends}")
file(WRITE "${CMAKE_BINARY_DIR}/version.txt" "${QGC_APP_VERSION}")
file(APPEND "${CMAKE_BINARY_DIR}/configure.log" "configured\n")
