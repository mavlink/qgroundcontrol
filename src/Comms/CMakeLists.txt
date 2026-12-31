qgc_add_module(
    SOURCES
        CommsQmlTypes.h
        LogReplayLinkController.cc
        LogReplayLinkController.h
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

# Keep settings, protocol routing and simulated vehicles out of the transport library.
qt_add_library(
    QGCLinkManager STATIC
    LinkManager.cc
    LogReplayLink.cc
    MAVLinkProtocol.cc
)
target_sources(
    QGCLinkManager
    PUBLIC
        FILE_SET HEADERS
        FILES
            LinkManager.h
            LogReplayLink.h
            MAVLinkProtocol.h
)
target_link_libraries(
    QGCLinkManager
    PUBLIC QGCComms
    PRIVATE
        QGCAppMessages
        QGCLoggingCategory
        QGCObjectModels
        QGCSettings
)
set_property(
    TARGET QGCLinkManager
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCLinkManager)

add_subdirectory(Serial)
add_subdirectory(Bluetooth)
add_subdirectory(MockLink)
