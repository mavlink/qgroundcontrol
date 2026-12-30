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

qgc_add_module(
    SOURCES
        MockLink.cc
        MockLink.h
        MockLinkCamera.cc
        MockLinkCamera.h
        MockLinkFTP.cc
        MockLinkFTP.h
        MockLinkGimbal.cc
        MockLinkGimbal.h
        MockLinkWorker.cc
        MockLinkWorker.h
        MockLinkMissionItemHandler.cc
        MockLinkMissionItemHandler.h
        MockLinkPX4Calibration.cc
        MockLinkPX4Calibration.h
        MockLinkRTK.cc
        MockLinkRTK.h
)

# Isolate the SDK headers from the rest of MockLink.
if(QGC_ENABLE_GST_VIDEOSTREAMING)
    add_library(QGCMockVideoServer STATIC MockVideoStreamServer.cc)
    target_link_libraries(QGCMockVideoServer PRIVATE QGCLoggingCategory)
else()
    add_library(QGCMockVideoServer STATIC MockVideoStreamServerNull.cc)
endif()
target_link_libraries(QGCMockVideoServer PUBLIC Qt6::Core)
target_link_libraries(QGCCore PUBLIC QGCMockVideoServer)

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
    QGCCore mocklink_resources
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
