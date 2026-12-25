qt_add_library(
    QGCConcurrency STATIC
    AutoSuspendGuard.h
    BackgroundJob.cc
    BackgroundJob.h
    QGCMutex.h
)

target_link_libraries(
    QGCConcurrency
    PUBLIC Qt6::Core
    PRIVATE Qt6::Concurrent
)

target_include_directories(QGCConcurrency PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE QGCConcurrency)
