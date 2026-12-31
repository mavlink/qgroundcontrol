if(NOT QGC_ENABLE_MOCKLINK)
    return()
endif()

# LinkConfiguration::LinkType and the configuration factory include MockLink in these builds.
target_compile_definitions(QGCComms PUBLIC QGC_ENABLE_MOCKLINK)
target_link_libraries(QGCComms PUBLIC Qt6::Positioning)
target_sources(
    QGCComms
    PRIVATE
        MockConfiguration.cc
    PUBLIC
        FILE_SET mock
        TYPE HEADERS
        FILES
            MockConfiguration.h
)

target_sources(
    QGCLinkManager
    PRIVATE
        MockLink.cc
        MockLinkCamera.cc
        MockLinkFTP.cc
        MockLinkGimbal.cc
        MockLinkWorker.cc
        MockLinkMissionItemHandler.cc
        MockLinkPX4Calibration.cc
        MockLinkRTK.cc
    PUBLIC
        FILE_SET mock
        TYPE HEADERS
        FILES
            MockLink.h
            MockLinkCamera.h
            MockLinkFTP.h
            MockLinkGimbal.h
            MockLinkWorker.h
            MockLinkMissionItemHandler.h
            MockLinkPX4Calibration.h
            MockLinkRTK.h
)
target_link_libraries(
    QGCLinkManager
    PUBLIC
        QGCGPSCore
        QGCMockVideoServer
    PRIVATE
        QGCFactSystem
        QGCMath
        QGCSecureMemory
)

# VideoManager/GStreamer supplies the implementation when streaming is enabled.
add_library(QGCMockVideoServer STATIC)
target_sources(
    QGCMockVideoServer
    PUBLIC
        FILE_SET HEADERS
        FILES
            MockVideoStreamServer.h
)
target_link_libraries(QGCMockVideoServer PUBLIC Qt6::Core)
if(NOT QGC_ENABLE_GST_VIDEOSTREAMING)
    target_sources(
        QGCMockVideoServer
        PRIVATE
            MockVideoStreamServerNull.cc
    )
endif()

set_source_files_properties(
    MockLink.Camera.Definition.xml
    PROPERTIES
        QT_RESOURCE_ALIAS Camera.Definition.xml
)
set_source_files_properties(
    MockLink.General.MetaData.json
    PROPERTIES
        QT_RESOURCE_ALIAS General.MetaData.json
)
set_source_files_properties(
    MockLink.General.MetaData.json.xz
    PROPERTIES
        QT_RESOURCE_ALIAS General.MetaData.json.xz
)
set_source_files_properties(
    MockLink.Parameter.MetaData.json.xz
    PROPERTIES
        QT_RESOURCE_ALIAS Parameter.MetaData.json.xz
)
set_source_files_properties(
    MockLink.Parameter.MetaData.json
    PROPERTIES
        QT_RESOURCE_ALIAS Parameter.MetaData.json
)
qt_add_resources(
    QGCLinkManager mocklink_resources
    PREFIX "/MockLink"
    FILES
        APM/Copter.4.5.params
        APM/Copter.4.6.params
        APM/Plane.4.5.params
        APM/Plane.4.6.params
        APM/Rover.4.5.params
        APM/Rover.4.6.params
        APM/Sub.4.5.params
        BetaflightMockLink.params
        GenericMockLink.params
        PX4MockLink.params
        MockLink.Camera.Definition.xml
        MockLink.General.MetaData.json
        MockLink.General.MetaData.json.xz
        MockLink.Parameter.MetaData.json.xz
        MockLink.Parameter.MetaData.json
)
qgc_configure_local_targets()
