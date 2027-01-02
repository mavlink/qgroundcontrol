if(NOT QGC_DISABLE_BETAFLIGHT_PLUGIN_FACTORY)
    target_sources(
        QGCCore
        PRIVATE
            BetaflightFirmwarePluginFactory.cc
            BetaflightFirmwarePluginFactory.h
    )
endif()

qgc_add_module(
    SOURCES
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
        Betaflight-MavCmdInfoCommon.json
)
