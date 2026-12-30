qt_add_library(
    QGCConcurrency STATIC
    BackgroundJob.cc
    CompressedSignals.cc
)
set_target_properties(
    QGCConcurrency
    PROPERTIES
        AUTOMOC ON
)

target_link_libraries(
    QGCConcurrency
    PUBLIC Qt6::Core
    PRIVATE
        Qt6::Concurrent
        QGCLoggingCategory
)

target_sources(
    QGCConcurrency
    PUBLIC
        FILE_SET HEADERS
        FILES
            AutoSuspendGuard.h
            BackgroundJob.h
            CompressedSignals.h
            QGCMutex.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
