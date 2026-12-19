# ============================================================================
# Vehicle Unit Tests
# Tests for vehicle connection, FTP, MAVLink commands, and link management
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        APMAirframeComponentControllerTest.cc
        APMAirframeComponentControllerTest.h
        APMCalibrationStatusTextTest.cc
        APMCalibrationStatusTextTest.h
        APMParamValueTest.cc
        APMParamValueTest.h
        APMStartMissionTest.cc
        APMStartMissionTest.h
        BatteryFactGroupTest.cc
        BatteryFactGroupTest.h
        BetaflightFirmwarePluginTest.cc
        BetaflightFirmwarePluginTest.h
        FirmwarePluginTest.cc
        FirmwarePluginTest.h
        FTPManagerTest.cc
        FTPManagerTest.h
        FTPControllerTest.cc
        FTPControllerTest.h
        GenericFirmwareCommandFallbackTest.cc
        GenericFirmwareCommandFallbackTest.h
        GuidedModeROITest.cc
        GuidedModeROITest.h
        InitialConnectTest.cc
        InitialConnectTest.h
        InitialConnectPeripheralStartupTest.cc
        InitialConnectPeripheralStartupTest.h
        MAVLinkLogManagerTest.cc
        MAVLinkLogManagerTest.h
        MavCommandQueueReentrancyTest.cc
        MavCommandQueueReentrancyTest.h
        MessageIntervalManagerTest.cc
        MessageIntervalManagerTest.h
        MultiVehicleManagerTest.cc
        MultiVehicleManagerTest.h
        PX4CalibrationStatusTextTest.cc
        PX4CalibrationStatusTextTest.h
        PX4ExternalFlightModesTest.cc
        PX4ExternalFlightModesTest.h
        PX4HasGripperTest.cc
        PX4HasGripperTest.h
        PX4RepositionTest.cc
        PX4RepositionTest.h
        PX4TakeoffTest.cc
        PX4TakeoffTest.h
        RebootToRomBootloaderTest.cc
        RebootToRomBootloaderTest.h
        RemoteIDManagerTest.cc
        RemoteIDManagerTest.h
        RequestMessageTest.cc
        RequestMessageTest.h
        SendMavCommandWithHandlerTest.cc
        SendMavCommandWithHandlerTest.h
        SendMavCommandWithSignallingTest.cc
        SendMavCommandWithSignallingTest.h
        SetEstimatorOriginTest.cc
        SetEstimatorOriginTest.h
        SetHomeTest.cc
        SetHomeTest.h
        StandardModesTest.cc
        StandardModesTest.h
        TerrainProtocolHandlerTest.cc
        TerrainProtocolHandlerTest.h
        TrajectoryPointsTest.cc
        TrajectoryPointsTest.h
        VehicleAirborneTest.cc
        VehicleAirborneTest.h
        VehicleDistanceSensorFactGroupTest.cc
        VehicleDistanceSensorFactGroupTest.h
        VehicleEFIFactGroupTest.cc
        VehicleEFIFactGroupTest.h
        VehicleEstimatorStatusFactGroupTest.cc
        VehicleEstimatorStatusFactGroupTest.h
        VehicleFactGroupTest.cc
        VehicleFactGroupTest.h
        VehicleFirmwareUpdateTest.cc
        VehicleFirmwareUpdateTest.h
        VehicleGPSFactGroupTest.cc
        VehicleGPSFactGroupTest.h
        VehicleLinkManagerTest.cc
        VehicleLinkManagerTest.h
        VehicleReadinessTest.cc
        VehicleReadinessTest.h
        VehicleRPMFactGroupTest.cc
        VehicleRPMFactGroupTest.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Component Information Tests
# ----------------------------------------------------------------------------
add_subdirectory(ComponentInformation)

add_qgc_test(APMAirframeComponentControllerTest LABELS Integration Vehicle)
add_qgc_test(APMCalibrationStatusTextTest LABELS Integration Vehicle)
add_qgc_test(APMParamValueTest LABELS Integration Vehicle)
add_qgc_test(APMStartMissionTest LABELS Integration Vehicle)
add_qgc_test(BatteryFactGroupTest LABELS Unit Vehicle)
add_qgc_test(BetaflightFirmwarePluginTest LABELS Integration Vehicle)
add_qgc_test(FirmwarePluginTest LABELS Unit Vehicle)
add_qgc_test(FTPControllerTest LABELS Integration Vehicle RESOURCE_LOCK TempFiles)
add_qgc_test(FTPManagerTest LABELS Integration Vehicle)
if(NOT QGC_NO_SERIAL_LINK)
    target_sources(
        QGCUnitTests
        PRIVATE
            FirmwareCatalogTest.cc
            FirmwareCatalogTest.h
            FirmwareUpgradeControllerTest.cc
            FirmwareUpgradeControllerTest.h
    )
    add_qgc_test(FirmwareCatalogTest LABELS Unit Vehicle)
    add_qgc_test(FirmwareUpgradeControllerTest LABELS Unit Vehicle)
endif()
add_qgc_test(GenericFirmwareCommandFallbackTest LABELS Integration Vehicle)
add_qgc_test(GuidedModeROITest LABELS Integration Vehicle)
add_qgc_test(GuidedModeROIAPMTest LABELS Integration Vehicle)
add_qgc_test(InitialConnectTest LABELS Integration Vehicle)
add_qgc_test(InitialConnectPeripheralStartupTest LABELS Integration Vehicle)
add_qgc_test(MAVLinkLogManagerTest LABELS Integration Vehicle)
add_qgc_test(MavCommandQueueReentrancyTest LABELS Integration Vehicle)
add_qgc_test(MessageIntervalManagerTest LABELS Integration Vehicle)
add_qgc_test(MultiVehicleManagerTest LABELS Integration Vehicle)
add_qgc_test(PX4CalibrationStatusTextTest LABELS Integration Vehicle)
add_qgc_test(PX4ExternalFlightModesTest LABELS Unit Vehicle)
add_qgc_test(PX4HasGripperTest LABELS Integration Vehicle)
add_qgc_test(PX4RepositionTest LABELS Integration Vehicle)
add_qgc_test(PX4TakeoffTest LABELS Integration Vehicle)
add_qgc_test(RebootToRomBootloaderTest LABELS Integration Vehicle)
add_qgc_test(RemoteIDManagerTest LABELS Integration Vehicle)
add_qgc_test(RequestMessageTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(SendMavCommandWithHandlerTest LABELS Integration Vehicle)
add_qgc_test(SendMavCommandWithSignallingTest LABELS Integration Vehicle)
add_qgc_test(SetEstimatorOriginTest LABELS Integration Vehicle)
add_qgc_test(SetHomeTest LABELS Integration Vehicle)
add_qgc_test(StandardModesTest LABELS Integration Vehicle)
add_qgc_test(TerrainProtocolHandlerTest LABELS Integration Vehicle Terrain)
add_qgc_test(TrajectoryPointsTest LABELS Unit Vehicle)
add_qgc_test(VehicleAirborneTest LABELS Integration Vehicle)
add_qgc_test(VehicleDistanceSensorFactGroupTest LABELS Integration Vehicle)
add_qgc_test(VehicleEFIFactGroupTest LABELS Unit Vehicle)
add_qgc_test(VehicleEstimatorStatusFactGroupTest LABELS Unit Vehicle)
add_qgc_test(VehicleFactGroupTest LABELS Integration Vehicle)
add_qgc_test(VehicleFirmwareUpdateTest LABELS Integration Vehicle)
add_qgc_test(VehicleGPSFactGroupTest LABELS Unit GPS)
add_qgc_test(VehicleLinkManagerTest LABELS Integration Vehicle SERIAL)
add_qgc_test(VehicleReadinessTest LABELS Unit Vehicle)
add_qgc_test(VehicleReadinessPX4Test LABELS Integration Vehicle)
add_qgc_test(VehicleReadinessAPMTest LABELS Integration Vehicle)
add_qgc_test(VehicleRPMFactGroupTest LABELS Unit Vehicle)
