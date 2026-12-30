# Link management, log playback and protocol routing use application services.
qgc_add_module(
    SOURCES
        CommsQmlTypes.h
        LinkManager.cc
        LinkManager.h
        LogReplayLink.cc
        LogReplayLink.h
        LogReplayLinkController.cc
        LogReplayLinkController.h
        MAVLinkProtocol.cc
        MAVLinkProtocol.h
)

qt_add_library(
    QGCComms STATIC
    LinkConfiguration.cc
    LinkInterface.cc
    LogReplayConfiguration.cc
    MAVLinkChannelPool.cc
    TCPLink.cc
    UDPLink.cc
)
target_sources(
    QGCComms
    PUBLIC
        FILE_SET HEADERS
        FILES
            LinkConfiguration.h
            LinkInterface.h
            LogReplayConfiguration.h
            MAVLinkChannelPool.h
            TCPLink.h
            UDPLink.h
)
target_link_libraries(
    QGCComms
    PUBLIC
        Qt6::Core
        Qt6::Network
        QGCConcurrency
        QGCIO
        QGCMAVLink
    PRIVATE
        Qt6::Qml
        QGCAppMessages
        QGCLoggingCategory
        QGCNetwork
)
set_property(
    TARGET QGCComms
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCComms)

add_subdirectory(Serial)
add_subdirectory(Bluetooth)
add_subdirectory(MockLink)
