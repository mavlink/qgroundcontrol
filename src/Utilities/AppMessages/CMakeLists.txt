qt_add_library(QGCAppMessages STATIC AppMessages.cc)

target_link_libraries(QGCAppMessages PUBLIC Qt6::Core)

target_sources(
    QGCAppMessages
    PUBLIC
        FILE_SET HEADERS
        FILES
            AppMessages.h
)
