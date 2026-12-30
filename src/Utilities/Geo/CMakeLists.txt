add_subdirectory(Units)

qt_add_library(
    QGCGeoMath STATIC
    Geodesy.cc
    Geodesy.h
    GeographicLibData.cc
    GeographicLibData.h
    GeoidHeight.cc
    GeoidHeight.h
    GeomagneticField.cc
    GeomagneticField.h
    PlanarGeometry.cc
    PlanarGeometry.h
    TileMath.cc
    TileMath.h
)

include(GeographicLib.cmake)

CPMAddPackage(
    NAME clipper2
    VERSION 2.0.1
    GITHUB_REPOSITORY AngusJohnson/Clipper2
    GIT_TAG Clipper2_2.0.1
    SOURCE_SUBDIR CPP
    FIND_PACKAGE_ARGUMENTS "NAMES Clipper2 CONFIG"
    OPTIONS
        "CLIPPER2_USINGZ OFF"
        "CLIPPER2_UTILS OFF"
        "CLIPPER2_EXAMPLES OFF"
        "CLIPPER2_TESTS OFF"
)

if(TARGET Clipper2::Clipper2)
    set(_qgc_clipper2_target Clipper2::Clipper2)
elseif(TARGET Clipper2)
    set(_qgc_clipper2_target Clipper2)
    qgc_disable_dependency_warnings(Clipper2)
else()
    message(FATAL_ERROR "QGC: Clipper2 (required dependency) was not resolved")
endif()

target_link_libraries(
    QGCGeoMath
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Positioning
        QGCCoordinateUnits
    PRIVATE
        ${_qgc_clipper2_target}
        GeographicLib::GeographicLib
        QGCLoggingCategory
)

target_include_directories(QGCGeoMath PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(QGCCore PRIVATE QGCGeoMath)

qt_add_resources(
    QGCGeoMath magnetic_model
    PREFIX "/magnetic"
    BASE Magnetic
    FILES
        Magnetic/wmm2025.wmm
        Magnetic/wmm2025.wmm.cof
)

qt_add_resources(
    QGCGeoMath geoid
    PREFIX "/geoid"
    BASE Geoid
    FILES
        Geoid/egm96-15.pgm
)

add_subdirectory(Formats)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
