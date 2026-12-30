target_sources(
    QGCMAVLink
    PRIVATE
        MAVLinkSigning.cc
        SigningChannel.cc
        SigningController.cc
    PUBLIC
        FILE_SET signing
        TYPE HEADERS
        FILES
            MAVLinkSigning.h
            SigningChannel.h
            SigningController.h
            SigningFailure.h
            SigningKeyStore.h
            SigningStatus.h
)
target_link_libraries(
    QGCMAVLink
    PUBLIC
        QGCConcurrency
        QGCDiagnostics
    PRIVATE QGCSecureMemory
)
