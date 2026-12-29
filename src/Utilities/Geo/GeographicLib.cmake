include_guard(GLOBAL)

if(TARGET GeographicLib::GeographicLib)
    return()
endif()

if(NOT COMMAND CPMAddPackage)
    include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/modules/CPM.cmake")
endif()
include(GNUInstallDirs)

CPMAddPackage(
    NAME geographiclib
    VERSION 2.8
    GITHUB_REPOSITORY geographiclib/geographiclib
    GIT_TAG r2.8
    # System package installs its config as `GeographicLib`, not `geographiclib`.
    FIND_PACKAGE_ARGUMENTS "NAMES GeographicLib"
    OPTIONS
        "BUILD_BOTH_LIBS OFF"
        "APPLE_MULTIPLE_ARCHITECTURES OFF"
        "INCDIR OFF"
        "BINDIR OFF"
        "LIBDIR ${CMAKE_INSTALL_LIBDIR}"
        "DLLDIR ${CMAKE_INSTALL_BINDIR}"
        "CMAKEDIR OFF"
        "PKGDIR OFF"
)

if(NOT TARGET GeographicLib::GeographicLib)
    message(FATAL_ERROR "QGC: geographiclib (required dependency) was not resolved")
endif()

if(TARGET GeographicLib_STATIC AND COMMAND qgc_disable_dependency_warnings)
    qgc_disable_dependency_warnings(GeographicLib_STATIC)
endif()
