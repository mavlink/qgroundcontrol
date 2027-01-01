# ============================================================================
# QML UI Smoke Tests
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        Items/CameraPanelItems.h
        Items/FlyViewItems.cc
        Items/FlyViewItems.h
        Items/PlanViewItems.cc
        Items/PlanViewItems.h
        Items/PX4SensorsItems.cc
        Items/PX4SensorsItems.h
        FlightMapViewFixture.h
        QmlUITestBase.cc
        QmlUITestBase.h
        VehicleConfigUITestBase.cc
        VehicleConfigUITestBase.h
        OfflineMapUITestBase.cc
        OfflineMapUITestBase.h
        PlanPanelUITestBase.cc
        PlanPanelUITestBase.h
        # Manual perf benchmark: standalone-registered, deliberately NOT added
        # via add_qgc_test so no ctest/CI sweep ever runs it
        GeoMapPerfUITest.cc
        GeoMapPerfUITest.h
)

# Shares file-local constants with FlyViewGeoUITest.cc, so it cannot share a unity unit.
set_source_files_properties(
    FlyViewOccluderUITest.cc
    TARGET_DIRECTORY
    ${_qgc_test_target}
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# They keep a CPU busy
set(QGC_TEST_PROCESSORS 2)

add_qgc_test_suites(TopLevelViewsTest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test_suites(
    APMFreshFlashUITest
    APMMotorIdentificationUITest
    LABELS Integration NoSanitizer
    TIMEOUT 180
)
add_qgc_test_suites(
    APMVehicleConfigUITest
    PX4VehicleConfigUITest
    LABELS Integration NoSanitizer
    TIMEOUT 360
)
add_qgc_test_suites(
    PX4SensorsCalibrationUITest
    ToolbarIndicatorUITest
    LABELS Integration NoSanitizer
    TIMEOUT 180
    SHARDS 3
)
add_qgc_test_suites(APMSensorsCalibrationUITest LABELS Integration NoSanitizer TIMEOUT 240)
# StockUI: asserts stock UI elements that custom builds intentionally replace/omit
add_qgc_test_suites(
    PX4AirframeSetupUITest
    PX4BatteryUITest
    PX4FailsafesUITest
    PX4FlightModesUITest
    PX4SerialPortsUITest
    RebootToRomBootloaderUITest
    LABELS Integration NoSanitizer StockUI
    TIMEOUT 120
)
if(NOT QGC_NO_SERIAL_LINK)
    add_qgc_test_suites(FirmwareUpgradeUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120 SHARDS 3)
endif()
add_qgc_test_suites(JoystickButtonsUITest LABELS Integration Joystick NoSanitizer StockUI RESOURCE_LOCK Joystick TIMEOUT 120)
add_qgc_test_suites(FailureInjectionUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test_suites(AppCloseWarningUITest LABELS Integration MissionManager NoSanitizer TIMEOUT 120 SHARDS 3)
add_qgc_test_suites(FlyViewCameraZoomUITest LABELS Integration NoSanitizer TIMEOUT 120 SHARDS 4)
add_qgc_test_suites(
    FlyViewCameraCaptureUITest
    NTRIPSettingsUITest
    RemoteIDSettingsUITest
    LABELS Integration NoSanitizer
    TIMEOUT 120
)
add_qgc_test_suites(
    OnboardLogUITest
    ParameterDiffDialogUITest
    SettingsPageWidthUITest
    CriticalVehicleMessageUITest
    LABELS Integration NoSanitizer
    TIMEOUT 180
)

# Qt Quick 3D requires an RHI backend, which the default software Quick backend
# cannot provide. On Linux the offscreen platform exposes GLX (CI runs ctest
# under xvfb-run with Mesa llvmpipe), so drop the forced software backend and
# request RHI OpenGL — View3D then genuinely renders. On other hosts (e.g.
# macOS offscreen) the software backend stays, and QmlUITestBase ignores the
# warnings that View3D then gives.
set(_quick3d_env_mod "")
if(LINUX)
    set(_quick3d_env_mod ENV_MODIFICATION "QT_QUICK_BACKEND=unset:" "QSG_RHI_BACKEND=set:opengl")
endif()
add_qgc_test_suites(FlyViewGeoUITest LABELS Integration NoSanitizer TIMEOUT 120 SHARDS 4 ${_quick3d_env_mod})
add_qgc_test_suites(FlyViewOccluderUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_quick3d_env_mod})
# These click or check items on the Fly View map, which is the GeoMap
add_qgc_test_suites(
    FlyViewGuidedUnitsUITest
    FlyViewProximityRadarUITest
    FlyViewROIUITest
    LABELS Integration NoSanitizer
    TIMEOUT 120 ${_quick3d_env_mod}
)
add_qgc_test(FlyViewROIAPMUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_quick3d_env_mod})
# These open the offline maps tile set editor, which is a GeoMap
add_qgc_test_suites(OfflineMapEditorUITest LABELS Integration NoSanitizer TIMEOUT 180 SHARDS 3 ${_quick3d_env_mod})
add_qgc_test_suites(OfflineMapSetInfoUITest LABELS Integration NoSanitizer TIMEOUT 180 SHARDS 2 ${_quick3d_env_mod})
add_qgc_test_suites(OfflineMapImportExportUITest LABELS Integration NoSanitizer TIMEOUT 180 ${_quick3d_env_mod})
# Opens the Log Viewer map, which is a GeoMap
add_qgc_test_suites(LogViewerMapUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_quick3d_env_mod})
# Runs rows on the GeoMap Plan map, so it needs the same RHI environment
add_qgc_test_suites(PlanViewUITest LABELS Integration MissionManager NoSanitizer TIMEOUT 180 ${_quick3d_env_mod})
# StockUI: asserts stock UI elements that custom builds intentionally replace/omit
add_qgc_test_suites(PlanGeoMapUITest LABELS Integration MissionManager NoSanitizer StockUI TIMEOUT 180 SHARDS 4 ${_quick3d_env_mod})
add_qgc_test_suites(
    PlanComplexItemUITest
    PlanFenceUITest
    PlanPanelUITest
    LABELS Integration MissionManager NoSanitizer StockUI
    TIMEOUT 180
    SHARDS 2 ${_quick3d_env_mod}
)
add_qgc_test_suites(PlanRallyUITest LABELS Integration MissionManager NoSanitizer StockUI TIMEOUT 180 ${_quick3d_env_mod})
add_qgc_test_suites(PlanTerrainStatusUITest LABELS Integration MissionManager NoSanitizer StockUI TIMEOUT 180 ${_quick3d_env_mod})
