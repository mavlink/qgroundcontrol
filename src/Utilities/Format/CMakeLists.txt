qt_add_library(
    QGCFormat STATIC
    QGCFormat.cc
    ReleaseVersion.cc
)

target_link_libraries(QGCFormat PUBLIC Qt6::Core)

target_sources(
    QGCFormat
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCFormat.h
            ReleaseVersion.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
