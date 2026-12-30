if(NOT QGC_DISABLE_BETAFLIGHT_PLUGIN_FACTORY)
    target_sources(
        QGCCore
        PRIVATE
            BetaflightFirmwarePluginFactory.cc
            BetaflightFirmwarePluginFactory.h
    )
endif()

target_sources(
    QGCCore
    PRIVATE
        BetaflightCustomMode.h
        BetaflightFirmwarePlugin.cc
        BetaflightFirmwarePlugin.h
        BetaflightParameterMetaData.cc
        BetaflightParameterMetaData.h
)

qt_add_resources(
    QGCCore firmware_plugin_betaflight_resource
    PREFIX "/FirmwarePlugin/Betaflight"
    FILES
        BetaflightParameterFactMetaData.json
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
