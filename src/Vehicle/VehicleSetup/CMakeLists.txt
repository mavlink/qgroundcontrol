# ============================================================================
# Vehicle Setup Subsystem
# Vehicle configuration, calibration, and firmware upgrade
# ============================================================================

qgc_add_module(
    SOURCES
        RemoteControlCalibrationController.cc
        RemoteControlCalibrationController.h
)

if(NOT QGC_NO_SERIAL_LINK)
    target_sources(
        QGCCore
        PRIVATE
            Bootloader.cc
            Bootloader.h
            FirmwareCatalog.cc
            FirmwareCatalog.h
            FirmwareImage.cc
            FirmwareImage.h
            FirmwareUpgradeController.cc
            FirmwareUpgradeController.h
            FirmwareUpgradeServices.h
            PX4FirmwareUpgradeThread.cc
            PX4FirmwareUpgradeThread.h
    )
endif()

qt_add_library(VehicleSetupModule STATIC)

qgc_add_qml_module(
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
        JoystickActionDialog.qml
        JoystickComponent.qml
        JoystickComponentAdvancedSettings.qml
        JoystickComponentButtons.qml
        JoystickComponentButtonMonitor.qml
        JoystickComponentSettings.qml
        OpticalFlowSensor.qml
        RemoteControlAttitudeControls.qml
        RemoteControlCalibration.qml
        RemoteControlCalibrationCommands.qml
        RemoteControlChannelMonitor.qml
        RemoteControlChannelValueDisplay.qml
        RemoteControlStickDisplay.qml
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
    QGCCore vehiclesetup_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/FirmwareUpgradeIcon.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/VehicleSummaryIcon.png"
)
