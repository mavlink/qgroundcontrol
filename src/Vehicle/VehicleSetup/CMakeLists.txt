# ============================================================================
# Vehicle Setup Subsystem
# Vehicle configuration, calibration, and firmware upgrade
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        JoystickConfigController.cc
        JoystickConfigController.h
        RemoteControlCalibrationController.cc
        RemoteControlCalibrationController.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(NOT QGC_NO_SERIAL_LINK)
    target_sources(
        ${CMAKE_PROJECT_NAME}
        PRIVATE
            Bootloader.cc
            Bootloader.h
            FirmwareCatalog.cc
            FirmwareCatalog.h
            FirmwareImage.cc
            FirmwareImage.h
            FirmwareUpgradeController.cc
            FirmwareUpgradeController.h
            PX4FirmwareUpgradeThread.cc
            PX4FirmwareUpgradeThread.h
    )
endif()

qt_add_library(VehicleSetupModule STATIC)

qt_add_qml_module(
    VehicleSetupModule
    URI QGroundControl.VehicleSetup
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        FirmwareChooseStep.qml
        FirmwareConnectStep.qml
        FirmwareInstallStep.qml
        FirmwareReviewStep.qml
        FirmwareUpgrade.qml
        JoystickComponent.qml
        JoystickComponentAxes.qml
        JoystickComponentButtons.qml
        JoystickComponentButtonMonitor.qml
        JoystickComponentCommands.qml
        JoystickComponentMixing.qml
        JoystickComponentSettings.qml
        OpticalFlowSensor.qml
        RemoteControlCalibration.qml
        RemoteControlChannelMonitor.qml
        RemoteControlChannelValueDisplay.qml
        SetupParameterEditor.qml
        VehicleConfigView.qml
        VehicleSummary.qml
        VehicleSummaryCard.qml
        VehicleSummaryHeader.qml
        VehicleSummaryLabel.qml
        VehicleSummaryMasonry.qml
        VehicleSummaryTile.qml
    NO_PLUGIN
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} vehiclesetup_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/FirmwareUpgradeIcon.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/VehicleSummaryIcon.png"
)
