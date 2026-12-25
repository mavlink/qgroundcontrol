# ============================================================================
# APM AutoPilot Plugin
# ArduPilot-specific vehicle configuration and setup
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        APMAirframeComponent.cc
        APMAirframeComponent.h
        APMAirframeComponentController.cc
        APMAirframeComponentController.h
        APMAirspeedComponent.cc
        APMAirspeedComponent.h
        APMAutoPilotPlugin.cc
        APMAutoPilotPlugin.h
        APMBatteryComponent.cc
        APMBatteryComponent.h
        APMCollisionComponent.cc
        APMCollisionComponent.h
        APMESCComponent.cc
        APMESCComponent.h
        APMFailsafesComponent.cc
        APMFailsafesComponent.h
        APMFlightBehaviorComponent.cc
        APMFlightBehaviorComponent.h
        APMFlightModesComponent.cc
        APMFlightModesComponent.h
        APMFlightModesComponentController.cc
        APMFlightModesComponentController.h
        APMFollowComponent.cc
        APMFollowComponent.h
        APMFollowComponentController.cc
        APMFollowComponentController.h
        APMGimbalComponent.cc
        APMGimbalComponent.h
        APMHeliComponent.cc
        APMHeliComponent.h
        APMLightsComponent.cc
        APMLightsComponent.h
        APMLoggingComponent.cc
        APMLoggingComponent.h
        APMMotorComponent.cc
        APMMotorComponent.h
        APMMotorIdentificationController.cc
        APMMotorIdentificationController.h
        APMServoComponent.cc
        APMServoComponent.h
        APMPortsComponent.cc
        APMPortsComponent.h
        APMRadioComponent.cc
        APMRadioComponent.h
        APMRemoteSupportComponent.cc
        APMRemoteSupportComponent.h
        APMReturnLandComponent.cc
        APMReturnLandComponent.h
        APMSensorsComponent.cc
        APMSensorsComponent.h
        APMSensorsComponentController.cc
        APMSensorsComponentController.h
        APMSubFrameComponent.cc
        APMSubFrameComponent.h
        APMSubMotorComponentController.cc
        APMSubMotorComponentController.h
        APMTuningComponent.cc
        APMTuningComponent.h
        APMAdvancedTuningCopterComponent.cc
        APMAdvancedTuningCopterComponent.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# APM QML Module
# ----------------------------------------------------------------------------
qt_add_library(AutoPilotPluginsAPMModule STATIC)

qt_add_qml_module(
    AutoPilotPluginsAPMModule
    URI QGroundControl.AutoPilotPlugins.APM
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        APMAirframeComponent.qml
        APMAirframeComponentSummary.qml
        APMAirspeedComponent.qml
        APMAirspeedComponentSummary.qml
        APMBatteryComponent.qml
        APMBatteryRows.js
        APMCalcAmpsPerVoltDialog.qml
        APMCalcVoltageDividerDialog.qml
        APMCollisionComponent.qml
        APMCollisionRows.js
        APMConfigRowsPage.qml
        APMESCComponent.qml
        APMEscRows.js
        APMFailsafeRows.js
        APMFailsafesComponent.qml
        APMFlightBehaviorComponent.qml
        APMFlightBehaviorRows.js
        APMFlightModesComponent.qml
        APMFlightModesComponentSummary.qml
        APMFollowComponent.qml
        APMFollowComponentSummary.qml
        APMGimbalComponent.qml
        APMGimbalInstance.qml
        APMGimbalParams.qml
        APMHeliComponent.qml
        APMLightsComponent.qml
        APMLightsComponentSummary.qml
        APMLoggingComponent.qml
        APMLoggingRows.js
        APMMotorComponent.qml
        APMMotorIdentification.qml
        APMServoComponent.qml
        APMNotSupported.qml
        APMPortsComponent.qml
        APMPortsRows.js
        APMRadioComponentSummary.qml
        APMRemoteSupportComponent.qml
        APMReturnLandComponent.qml
        APMReturnLandRows.js
        APMSensorsComponent.qml
        APMSensorsComponentSummary.qml
        APMSensorIdDecoder.qml
        APMSerialBaud.js
        APMSensorParams.qml
        APMSubFrameComponent.qml
        APMSubFrameComponentSummary.qml
        APMSubMotorComponent.qml
        APMTuningComponent.qml
        APMTuningRows.js
        APMAutoTuneChannelSelector.qml
        APMAdvancedTuningCopterComponent.qml
    NO_PLUGIN
)

# ----------------------------------------------------------------------------
# Code-generation: produce QML config pages from VehicleConfig.json definitions
# ----------------------------------------------------------------------------
# No page uses the generator at the moment; adding a <Name>.VehicleConfig.json to VehicleConfig/ turns it back on

set(APM_CONFIG_PAGES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/VehicleConfig")
set(APM_CONFIG_QML_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Each <Name>.VehicleConfig.json produces <Name>Component.qml; the generator lists them
file(GLOB _apm_config_page_definitions CONFIGURE_DEPENDS "${APM_CONFIG_PAGES_DIR}/*.VehicleConfig.json")

if(_apm_config_page_definitions)
    qgc_add_qml_codegen(
        GenerateConfigQmlAPM GENERATE_AT_CONFIGURE LIST_OUTPUTS
        GENERATOR_MODULE tools.generators.config_qml.generate_pages
        OUTPUT_DIR "${APM_CONFIG_QML_GEN_DIR}"
        EXTRA_ARGS --pages-dir "${APM_CONFIG_PAGES_DIR}"
        DEPENDS ${_apm_config_page_definitions}
        COMMENT "Generating APM QML config pages from VehicleConfig.json definitions"
    )

    # Ensure generated files exist before the module is built
    add_dependencies(AutoPilotPluginsAPMModule GenerateConfigQmlAPM)

    # VehicleComponent::vehicleConfigJson() reads each definition at runtime
    file(
        GLOB _apm_config_page_resources
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "${APM_CONFIG_PAGES_DIR}/*.VehicleConfig.json"
    )
    qt_target_qml_sources(AutoPilotPluginsAPMModule QML_FILES ${GenerateConfigQmlAPM_OUTPUTS} RESOURCES ${_apm_config_page_resources})
endif()

# ----------------------------------------------------------------------------
# APM Component Metadata
# ----------------------------------------------------------------------------
qt_add_resources(
    ${CMAKE_PROJECT_NAME} autopilot_plugin_apm_resource
    PREFIX "/json"
    FILES
        APMFollowComponent.FactMetaData.json
        APMMotorLayouts.json
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} autopilot_plugin_apm_images
    PREFIX "/res"
    BASE "${CMAKE_SOURCE_DIR}/resources"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/helicoptericon.svg"
)

# Sub frame images: registered under URL /qmlimages/Frames/<NiceName>.png with
# on-disk filenames mapped via QT_RESOURCE_ALIAS.
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/bluerov-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "BlueROV1.png"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple3-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "SimpleROV-3.png"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple4-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "SimpleROV-4.png"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple5-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "SimpleROV-5.png"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/vectored-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "Vectored.png"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/vectored6dof-frame.png"
    PROPERTIES
        QT_RESOURCE_ALIAS "Vectored6DOF.png"
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} autopilot_plugin_apm_frames
    PREFIX "/qmlimages/Frames"
    BASE "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images"
    FILES
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/bluerov-frame.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple3-frame.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple4-frame.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/simple5-frame.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/vectored-frame.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/vectored6dof-frame.png"
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} autopilot_plugin_apm_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images"
    FILES
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/ForwardingSupportIcon.svg"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/ForwardingSupportIconGreen.svg"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/LightsComponentIcon.png"
        "${CMAKE_SOURCE_DIR}/src/AutoPilotPlugins/APM/Images/SubFrameComponentIcon.png"
)
