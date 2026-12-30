qgc_add_module(
    SOURCES
        MapGeometryQmlTypes.h
)

qt_add_library(
    QGCMapGeometry STATIC
    QGCMapCircle.cc
    QGCQGeoCoordinate.cc
)
target_sources(
    QGCMapGeometry
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCMapCircle.h
            QGCQGeoCoordinate.h
)
target_link_libraries(
    QGCMapGeometry
    PUBLIC
        Qt6::Positioning
        QGCFactSystem
    PRIVATE
        Qt6::Qml
        QGCParsing
)
qgc_add_json_resources(json_map_geometry TARGET QGCMapGeometry)
target_link_libraries(QGCCore PUBLIC QGCMapGeometry)
