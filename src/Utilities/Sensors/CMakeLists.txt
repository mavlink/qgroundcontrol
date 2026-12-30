qt_add_library(
    QGCSensors STATIC
    QGCSensors.cc
    QGCSensors.h
)

target_link_libraries(
    QGCSensors
    PUBLIC
        QGCGeoMath
        Qt6::Core
        Qt6::Gui
        Qt6::Sensors
    PRIVATE QGCLoggingCategory
)

target_include_directories(QGCSensors PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Public for its Qt module's plugins, see src/CMakeLists.txt
target_link_libraries(QGCCore PUBLIC QGCSensors)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
