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

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE QGCSensors)
