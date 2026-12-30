qt_add_library(
    QGCFileSystem STATIC
    QGCFileHelper.cc
    QGCFileWatcher.cc
    QGCFileWriter.cc
)
set_target_properties(
    QGCFileSystem
    PROPERTIES
        AUTOMOC ON
)

target_link_libraries(
    QGCFileSystem
    PUBLIC
        QGCConcurrency
        Qt6::Core
    PRIVATE QGCLoggingCategory
)

target_sources(
    QGCFileSystem
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCFileHelper.h
            QGCFileWatcher.h
            QGCFileWriter.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
