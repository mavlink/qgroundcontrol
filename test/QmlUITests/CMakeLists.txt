# ============================================================================
# QML UI Smoke Tests
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/QmlUITestBase.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/QmlUITestBase.h
        ${CMAKE_CURRENT_SOURCE_DIR}/VehicleConfigUITestBase.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/VehicleConfigUITestBase.h
        ${CMAKE_CURRENT_SOURCE_DIR}/TopLevelViewsTest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/TopLevelViewsTest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4VehicleConfigUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4VehicleConfigUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/APMVehicleConfigUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/APMVehicleConfigUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/ToolbarIndicatorUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/ToolbarIndicatorUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PlanViewUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PlanViewUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PlanPanelUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PlanPanelUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4SensorsCalibrationUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4SensorsCalibrationUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/APMSensorsCalibrationUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/APMSensorsCalibrationUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/APMMotorIdentificationUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/APMMotorIdentificationUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/APMFreshFlashUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/APMFreshFlashUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4AirframeSetupUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4AirframeSetupUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4BatteryUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4BatteryUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4FailsafesUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4FailsafesUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4FlightModesUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4FlightModesUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4SerialPortsUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/PX4SerialPortsUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/RebootToRomBootloaderUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/RebootToRomBootloaderUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FailureInjectionUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FailureInjectionUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/AppCloseWarningUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/AppCloseWarningUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewCameraCaptureUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewCameraCaptureUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewCameraZoomUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewCameraZoomUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewGuidedUnitsUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewGuidedUnitsUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewProximityRadarUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewProximityRadarUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewROIUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewROIUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewGeoUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewGeoUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewOccluderUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewOccluderUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapUITestBase.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapUITestBase.h
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapEditorUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapEditorUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapSetInfoUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapSetInfoUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapImportExportUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/OfflineMapImportExportUITest.h
        # Manual perf benchmark: standalone-registered, deliberately NOT added
        # via add_qgc_test so no ctest/CI sweep ever runs it
        ${CMAKE_CURRENT_SOURCE_DIR}/GeoMapPerfUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/GeoMapPerfUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/NTRIPSettingsUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/NTRIPSettingsUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/LogViewerMapUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/LogViewerMapUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/OnboardLogUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/OnboardLogUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/ParameterDiffDialogUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/ParameterDiffDialogUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/RemoteIDSettingsUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/RemoteIDSettingsUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/SettingsPageWidthUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/SettingsPageWidthUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/Viewer3DUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/Viewer3DUITest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/CriticalVehicleMessageUITest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/CriticalVehicleMessageUITest.h
)

# Shares file-local constants with FlyViewGeoUITest.cc, so it cannot share a unity unit.
set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/FlyViewOccluderUITest.cc
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(TopLevelViewsTest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test(PX4VehicleConfigUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(APMVehicleConfigUITest LABELS Integration NoSanitizer TIMEOUT 360)
add_qgc_test(ToolbarIndicatorUITest LABELS Integration NoSanitizer TIMEOUT 180 SHARDS 3)
add_qgc_test(PX4SensorsCalibrationUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(APMSensorsCalibrationUITest LABELS Integration NoSanitizer TIMEOUT 240)
add_qgc_test(APMFreshFlashUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(APMMotorIdentificationUITest LABELS Integration NoSanitizer TIMEOUT 180)
# StockUI: asserts stock UI elements that custom builds intentionally replace/omit
add_qgc_test(PX4AirframeSetupUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(PX4BatteryUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(PX4FailsafesUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(PX4FlightModesUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(PX4SerialPortsUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(RebootToRomBootloaderUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
if(NOT QGC_NO_SERIAL_LINK)
    target_sources(
        QGCUnitTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/FirmwareUpgradeUITest.cc
            ${CMAKE_CURRENT_SOURCE_DIR}/FirmwareUpgradeUITest.h
    )
    add_qgc_test(FirmwareUpgradeUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
endif()
add_qgc_test(FailureInjectionUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120)
add_qgc_test(AppCloseWarningUITest LABELS Integration NoSanitizer TIMEOUT 120 SHARDS 5)
add_qgc_test(FlyViewCameraCaptureUITest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test(FlyViewCameraZoomUITest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test(NTRIPSettingsUITest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test(OnboardLogUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(ParameterDiffDialogUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(RemoteIDSettingsUITest LABELS Integration NoSanitizer TIMEOUT 120)
add_qgc_test(SettingsPageWidthUITest LABELS Integration NoSanitizer TIMEOUT 180)
add_qgc_test(CriticalVehicleMessageUITest LABELS Integration NoSanitizer TIMEOUT 180)

# Qt Quick 3D requires an RHI backend, which the default software Quick backend
# cannot provide. On Linux the offscreen platform exposes GLX (CI runs ctest
# under xvfb-run with Mesa llvmpipe), so drop the forced software backend and
# request RHI OpenGL — View3D then genuinely renders. On other hosts (e.g.
# macOS offscreen) the software backend stays and the tests assert the
# documented View3D fallback warnings instead.
set(_viewer3d_env_mod "")
if(LINUX)
    set(_viewer3d_env_mod ENV_MODIFICATION "QT_QUICK_BACKEND=unset:" "QSG_RHI_BACKEND=set:opengl")
endif()
add_qgc_test(Viewer3DUITest LABELS Integration NoSanitizer StockUI TIMEOUT 120 ${_viewer3d_env_mod})
add_qgc_test(FlyViewGeoUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
add_qgc_test(FlyViewOccluderUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
# These click or check items on the Fly View map, which is the GeoMap
add_qgc_test(FlyViewGuidedUnitsUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
add_qgc_test(FlyViewProximityRadarUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
add_qgc_test(FlyViewROIUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
add_qgc_test(FlyViewROIAPMUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
# These open the offline maps tile set editor, which is a GeoMap
add_qgc_test(OfflineMapEditorUITest LABELS Integration NoSanitizer TIMEOUT 180 SHARDS 3 ${_viewer3d_env_mod})
add_qgc_test(OfflineMapSetInfoUITest LABELS Integration NoSanitizer TIMEOUT 180 SHARDS 2 ${_viewer3d_env_mod})
add_qgc_test(OfflineMapImportExportUITest LABELS Integration NoSanitizer TIMEOUT 180 ${_viewer3d_env_mod})
# Opens the Log Viewer map, which is a GeoMap
add_qgc_test(LogViewerMapUITest LABELS Integration NoSanitizer TIMEOUT 120 ${_viewer3d_env_mod})
# Runs rows on the GeoMap Plan map, so it needs the same RHI environment
add_qgc_test(PlanViewUITest LABELS Integration NoSanitizer TIMEOUT 180 ${_viewer3d_env_mod})
# StockUI: asserts stock UI elements that custom builds intentionally replace/omit
add_qgc_test(PlanPanelUITest LABELS Integration NoSanitizer StockUI TIMEOUT 180 SHARDS 3 ${_viewer3d_env_mod})
