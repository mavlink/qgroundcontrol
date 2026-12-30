# ============================================================================
# Settings Module
# Application, vehicle, and user preference settings management
# ============================================================================

qgc_add_module(
    SOURCES
        SettingsQmlTypes.h
)

qt_add_library(
    QGCSettings STATIC
    ADSBVehicleManagerSettings.cc
    APMMavlinkStreamRateSettings.cc
    AppSettings.cc
    AutoConnectSettings.cc
    BatteryIndicatorSettings.cc
    CameraSettings.cc
    FirmwareUpgradeSettings.cc
    FlightMapSettings.cc
    FlightModeSettings.cc
    FlyViewSettings.cc
    GPSCorrectionSettings.cc
    GimbalControllerSettings.cc
    JoystickManagerSettings.cc
    JoystickSettings.cc
    LogManagerSettings.cc
    LogViewerSettings.cc
    MapsSettings.cc
    MavlinkActionsSettings.cc
    MavlinkSettings.cc
    NTRIPSavedCaster.cc
    NTRIPSettings.cc
    OfflineMapsSettings.cc
    PlanViewSettings.cc
    PositionReceiverSettings.cc
    RTKBaseSite.cc
    RTKSettings.cc
    RemoteIDSettings.cc
    SettingsGroup.cc
    SettingsManager.cc
    UnitsSettings.cc
    UnitsSettingsTranslations.cc
    VideoSettings.cc
)
target_sources(
    QGCSettings
    PUBLIC
        FILE_SET HEADERS
        FILES
            ADSBVehicleManagerSettings.h
            APMMavlinkStreamRateSettings.h
            AppSettings.h
            AutoConnectSettings.h
            BatteryIndicatorSettings.h
            CameraSettings.h
            FirmwareUpgradeSettings.h
            FlightMapSettings.h
            FlightModeSettings.h
            FlyViewSettings.h
            GPSCorrectionSettings.h
            GimbalControllerSettings.h
            JoystickManagerSettings.h
            JoystickSettings.h
            LogManagerSettings.h
            LogViewerSettings.h
            MapsSettings.h
            MavlinkActionsSettings.h
            MavlinkSettings.h
            NTRIPSavedCaster.h
            NTRIPSettings.h
            OfflineMapsSettings.h
            PlanViewSettings.h
            PositionReceiverSettings.h
            RTKBaseSite.h
            RTKSettings.h
            RemoteIDSettings.h
            SavedList.h
            SettingsGroup.h
            SettingsManager.h
            UnitsSettings.h
            VideoSettings.h
)
target_link_libraries(
    QGCSettings
    PUBLIC
        Qt6::Qml
        QGCFactSystem
    PRIVATE
        Qt6::Multimedia
        QGCAppMessages
        QGCFileSystem
        QGCGPSCore
        QGCLoggingCategory
        QGCNTRIPHttp
        QGCParsing
)
if(ANDROID)
    target_link_libraries(QGCSettings PRIVATE QGCAndroidStorage)
endif()
set_property(
    TARGET QGCSettings
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_compile_definitions(QGCSettings PRIVATE $<$<NOT:$<BOOL:${QGC_STABLE_BUILD}>>:QGC_DAILY_BUILD>)
qgc_add_json_resources(json_app_settings TARGET QGCSettings)
target_link_libraries(QGCCore PUBLIC QGCSettings)
