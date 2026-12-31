qt_add_library(QGCFormat STATIC QGCFormat.cc)

target_link_libraries(QGCFormat PUBLIC Qt6::Core)

target_sources(
    QGCFormat
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCFormat.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
