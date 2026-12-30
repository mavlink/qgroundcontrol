add_library(QGCSecureMemory INTERFACE)

target_link_libraries(QGCSecureMemory INTERFACE Qt6::Core)

target_sources(
    QGCSecureMemory
    INTERFACE
        FILE_SET HEADERS
        FILES
            SecureMemory.h
)
