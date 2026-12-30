target_sources(
    QGCCore
    PRIVATE
        MAVLinkSigning.cc
        MAVLinkSigning.h
        SigningChannel.cc
        SigningChannel.h
        SigningController.cc
        SigningController.h
        SigningFailure.h
        SigningKeyStore.h
        SigningStatus.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
