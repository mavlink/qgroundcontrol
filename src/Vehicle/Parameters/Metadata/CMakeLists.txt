qt_add_library(QGCParameterMetaData STATIC ParameterMetaData.cc)
target_sources(
    QGCParameterMetaData
    PUBLIC
        FILE_SET HEADERS
        FILES
            ParameterMetaData.h
)
target_link_libraries(
    QGCParameterMetaData
    PUBLIC QGCFactSystem
    PRIVATE
        QGCCompression
        QGCLoggingCategory
        QGCParsing
)
target_link_libraries(QGCCore PUBLIC QGCParameterMetaData)
qgc_configure_local_targets()
