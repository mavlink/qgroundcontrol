qt_add_library(QGCDatabase STATIC QGCSqlHelper.cc)

target_link_libraries(
    QGCDatabase
    PUBLIC
        Qt6::Core
        Qt6::Sql
)

target_sources(
    QGCDatabase
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCSqlHelper.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
