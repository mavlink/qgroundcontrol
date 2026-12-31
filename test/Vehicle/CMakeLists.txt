# ============================================================================
# Vehicle Unit Tests
# Tests for vehicle connection, FTP, MAVLink commands, and link management
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Component Information Tests
# ----------------------------------------------------------------------------
add_subdirectory(ComponentInformation)
add_subdirectory(Parameters)
add_subdirectory(StateMachine)

add_qgc_test_suites(
    APMCalibrationStatusTextTest
    APMParamValueTest
    APMStartMissionTest
    BetaflightFirmwarePluginTest
    FTPManagerTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(
    BatteryFactGroupTest
    FirmwarePluginTest
    LABELS Unit Vehicle
)
if(NOT QGC_NO_SERIAL_LINK)
    add_qgc_test_suites(
        FirmwareCatalogTest
        FirmwareUpgradeControllerTest
        LABELS Unit Vehicle
    )
endif()
add_qgc_test_suites(
    GenericFirmwareCommandFallbackTest
    GuidedModeROITest
    LABELS Integration Vehicle
)
add_qgc_test(FTPManagerLinkTest LABELS Integration Vehicle)
add_qgc_test(GuidedModeROIAPMTest LABELS Integration Vehicle)
add_qgc_test_suites(
    InitialConnectTest
    InitialConnectPeripheralStartupTest
    MAVLinkLogManagerTest
    MavCommandQueueReentrancyTest
    MessageIntervalManagerTest
    MultiVehicleManagerTest
    PX4CalibrationStatusTextTest
    PX4HasGripperTest
    PX4RepositionTest
    PX4TakeoffTest
    RebootToRomBootloaderTest
    RemoteIDManagerTest
    SendMavCommandWithHandlerTest
    SendMavCommandWithSignallingTest
    SetEstimatorOriginTest
    SetHomeTest
    StandardModesTest
    VehicleAirborneTest
    VehicleDistanceSensorFactGroupTest
    VehicleFactGroupTest
    VehicleFirmwareUpdateTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(
    PX4ExternalFlightModesTest
    TrajectoryPointsTest
    VehicleReadinessTest
    LIGHTWEIGHT
        VehicleEFIFactGroupTest
        VehicleEstimatorStatusFactGroupTest
    LABELS Unit Vehicle
)
add_qgc_test_suites(RequestMessageTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test_suites(TerrainProtocolHandlerTest LABELS Integration Vehicle Terrain)
add_qgc_test_suites(VehicleGPSFactGroupTest LABELS Unit GPS)
add_qgc_test_suites(VehicleLinkManagerTest LABELS Integration Vehicle)
add_qgc_test(FirmwarePluginCommandTest LABELS Integration Vehicle)
add_qgc_test(VehicleReadinessPX4Test LABELS Integration Vehicle)
add_qgc_test(VehicleReadinessAPMTest LABELS Integration Vehicle)
add_qgc_test_suites(LIGHTWEIGHT VehicleRPMFactGroupTest LABELS Unit Vehicle)
