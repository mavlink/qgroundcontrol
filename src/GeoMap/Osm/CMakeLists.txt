# ============================================================================
# Buildings from OpenStreetMap files
# ============================================================================

qt_add_library(
    Osm3D STATIC
    OsmParserThread.cc
    OsmParserThread.h
)

target_include_directories(Osm3D PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(
    Osm3D
    PUBLIC
        Qt6::Core
        Qt6::Positioning
    PRIVATE QGCLogging
)

# libosmium pulls <windows.h> via std::filesystem; without these the
# min/max macros and missing M_PI break MSVC compilation of OsmParserThread.cc.
if(WIN32)
    target_compile_definitions(
        Osm3D
        PRIVATE
            _USE_MATH_DEFINES
            NOMINMAX
            WIN32_LEAN_AND_MEAN
    )
endif()

# ----------------------------------------------------------------------------
# libexpat — XML parser backend for libosmium
# ----------------------------------------------------------------------------

# Package name is EXPAT (not libexpat) so QGC_USE_SYSTEM_LIBS resolves via the
# builtin FindEXPAT module; CPM checks ${NAME}_FOUND = EXPAT_FOUND.
CPMAddPackage(
    NAME EXPAT
    GITHUB_REPOSITORY libexpat/libexpat
    GIT_TAG R_2_7_5
    SOURCE_SUBDIR expat
    OPTIONS
        "EXPAT_BUILD_TESTS OFF"
        "EXPAT_BUILD_EXAMPLES OFF"
        "EXPAT_BUILD_TOOLS OFF"
        "EXPAT_BUILD_DOCS OFF"
        "EXPAT_SHARED_LIBS OFF"
)

# EXPAT_ADDED: CPM built the static lib (target expat). Otherwise FindEXPAT resolved
# a system copy; alias its EXPAT::EXPAT onto the bare `expat` name Osm3D links.
if(EXPAT_ADDED)
    qgc_disable_dependency_warnings(expat)
elseif(EXPAT_FOUND)
    if(NOT TARGET expat AND TARGET EXPAT::EXPAT)
        add_library(expat ALIAS EXPAT::EXPAT)
    endif()
else()
    message(FATAL_ERROR "QGC: EXPAT (required dependency) was not resolved")
endif()

target_link_libraries(Osm3D PRIVATE expat)

# ----------------------------------------------------------------------------
# protozero — required by libosmium headers
# ----------------------------------------------------------------------------

CPMAddPackage(
    NAME protozero
    GITHUB_REPOSITORY mapbox/protozero
    GIT_TAG v1.8.1
    DOWNLOAD_ONLY YES
)

# ----------------------------------------------------------------------------
# libosmium — OSM data parsing (header-only, only OsmParserThread.cc consumes it)
# ----------------------------------------------------------------------------

CPMAddPackage(
    NAME libosmium
    GITHUB_REPOSITORY osmcode/libosmium
    GIT_TAG v2.23.0
    GIT_CONFIG "${QGC_GIT_NO_SUBMODULES}"
    DOWNLOAD_ONLY YES
)

target_include_directories(
    Osm3D SYSTEM
    PRIVATE
        ${protozero_SOURCE_DIR}/include
        ${libosmium_SOURCE_DIR}/include
)

# OsmBuildings uses the application's settings, so it is on the main target
target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        OsmBuildings.cc
        OsmBuildings.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Osm3D)
