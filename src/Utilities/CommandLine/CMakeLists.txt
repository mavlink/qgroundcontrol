qt_add_library(QGCCommandLine STATIC QGCCommandLineParser.cc)

# The parser leaves GStreamer's own options to GStreamer
target_compile_definitions(QGCCommandLine PRIVATE $<$<BOOL:${QGC_ENABLE_GST_VIDEOSTREAMING}>:QGC_GST_STREAMING>)

target_link_libraries(
    QGCCommandLine
    PUBLIC Qt6::Core
    PRIVATE
        QGCLoggingCategory
        QGCVersion
)

target_sources(
    QGCCommandLine
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCCommandLineParser.h
)

target_link_libraries(QGCCore PRIVATE QGCCommandLine)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
