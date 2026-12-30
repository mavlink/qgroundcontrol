qt_add_library(QGCConcurrency STATIC BackgroundJob.cc)
set_target_properties(
    QGCConcurrency
    PROPERTIES
        AUTOMOC ON
)

target_link_libraries(
    QGCConcurrency
    PUBLIC Qt6::Core
    PRIVATE Qt6::Concurrent
)

target_sources(
    QGCConcurrency
    PUBLIC
        FILE_SET HEADERS
        FILES
            AutoSuspendGuard.h
            BackgroundJob.h
            QGCMutex.h
)
