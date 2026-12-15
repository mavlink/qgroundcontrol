if(NOT QGC_DISABLE_BETAFLIGHT_PLUGIN_FACTORY)
    target_sources(
        ${CMAKE_PROJECT_NAME}
        PRIVATE
            BetaflightFirmwarePluginFactory.cc
            BetaflightFirmwarePluginFactory.h
    )
endif()

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        BetaflightCustomMode.h
        BetaflightFirmwarePlugin.cc
        BetaflightFirmwarePlugin.h
        BetaflightParameterMetaData.cc
        BetaflightParameterMetaData.h
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} firmware_plugin_betaflight_resource
    PREFIX "/FirmwarePlugin/Betaflight"
    FILES
        BetaflightParameterFactMetaData.json
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
