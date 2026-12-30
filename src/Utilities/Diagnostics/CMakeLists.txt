add_library(QGCDiagnostics INTERFACE)

target_sources(
    QGCDiagnostics
    INTERFACE
        FILE_SET HEADERS
        FILES
            EdgeTriggeredCounter.h
)
