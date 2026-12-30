# ============================================================================
# AutoPilot Plugins Unit Tests
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/PX4)

add_qgc_test_suites(
    APM/APMConfigRowsTest
    LIGHTWEIGHT
        APM/APMMotorLayoutTest
        PX4/AirframeComponentAirframesTest
        PX4/FailureInjectionTest
        PX4/PX4FlightModeConfigTest
        PX4/PX4SensorDeviceTest
        PX4/SensorsComponentControllerTest
        PX4/PX4SerialPortConfigTest
    LABELS Unit
)
add_qgc_test_suites(
    APM/APMMotorIdentificationControllerTest
    APM/APMSummaryItemsTest
    Betaflight/BetaflightSafetyComponentTest
    PX4/PX4FlightModesControllerTest
    PX4/PX4SummaryItemsTest
    LABELS Integration Vehicle
)
add_qgc_test_suites(APM/APMFreshFlashParamsTest LABELS Integration Vehicle TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test_suites(
    PX4/PX4BatteryControllerTest
    PX4/PX4SerialPortsControllerTest
    LABELS Integration Vehicle StockUI
)
