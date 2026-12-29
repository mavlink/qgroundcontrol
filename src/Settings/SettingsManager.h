#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QMap>
#include <QtQml/QQmlPropertyMap>
#include <QtQmlIntegration/qqmlintegration.h>

class ADSBVehicleManagerSettings;
class APMMavlinkStreamRateSettings;
class AppSettings;
class AutoConnectSettings;
class BatteryIndicatorSettings;
class CameraSettings;
class MavlinkActionsSettings;
class FirmwareUpgradeSettings;
class FlightMapSettings;
class FlightModeSettings;
class FlyViewSettings;
class GimbalControllerSettings;
class MapsSettings;
class OfflineMapsSettings;
class PlanViewSettings;
class PositionReceiverSettings;
class RemoteIDSettings;
class RTKSettings;
class UnitsSettings;
class NTRIPSettings;
class GPSCorrectionSettings;
class VideoSettings;
class Viewer3DSettings;
class MavlinkSettings;
class FactMetaData;
class JoystickManagerSettings;
class LogManagerSettings;
class LogViewerSettings;
class SettingsGroup;

/// \brief Provides access to all app settings
///
class SettingsManager : public QQmlPropertyMap
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("ADSBVehicleManagerSettings.h")
    Q_MOC_INCLUDE("APMMavlinkStreamRateSettings.h")
    Q_MOC_INCLUDE("AppSettings.h")
    Q_MOC_INCLUDE("AutoConnectSettings.h")
    Q_MOC_INCLUDE("BatteryIndicatorSettings.h")
    Q_MOC_INCLUDE("CameraSettings.h")
    Q_MOC_INCLUDE("MavlinkActionsSettings.h")
    Q_MOC_INCLUDE("FirmwareUpgradeSettings.h")
    Q_MOC_INCLUDE("FlightMapSettings.h")
    Q_MOC_INCLUDE("FlightModeSettings.h")
    Q_MOC_INCLUDE("FlyViewSettings.h")
    Q_MOC_INCLUDE("GimbalControllerSettings.h")
    Q_MOC_INCLUDE("MapsSettings.h")
    Q_MOC_INCLUDE("OfflineMapsSettings.h")
    Q_MOC_INCLUDE("PlanViewSettings.h")
    Q_MOC_INCLUDE("PositionReceiverSettings.h")
    Q_MOC_INCLUDE("RemoteIDSettings.h")
    Q_MOC_INCLUDE("RTKSettings.h")
    Q_MOC_INCLUDE("UnitsSettings.h")
    Q_MOC_INCLUDE("NTRIPSettings.h")
    Q_MOC_INCLUDE("GPSCorrectionSettings.h")
    Q_MOC_INCLUDE("VideoSettings.h")
    Q_MOC_INCLUDE("MavlinkSettings.h")
    Q_MOC_INCLUDE("JoystickManagerSettings.h")
    Q_MOC_INCLUDE("LogManagerSettings.h")
    Q_MOC_INCLUDE("LogViewerSettings.h")
    Q_MOC_INCLUDE("Viewer3DSettings.h")

    // clang-format off
    Q_PROPERTY(QObject* adsbVehicleManagerSettings   READ adsbVehicleManagerSettings   CONSTANT)
    Q_PROPERTY(QObject* apmMavlinkStreamRateSettings READ apmMavlinkStreamRateSettings CONSTANT)
    Q_PROPERTY(QObject* appSettings                  READ appSettings                  CONSTANT)
    Q_PROPERTY(QObject* autoConnectSettings          READ autoConnectSettings          CONSTANT)
    Q_PROPERTY(QObject* batteryIndicatorSettings     READ batteryIndicatorSettings     CONSTANT)
    Q_PROPERTY(QObject* cameraSettings               READ cameraSettings               CONSTANT)
    Q_PROPERTY(QObject* mavlinkActionsSettings       READ mavlinkActionsSettings       CONSTANT)
    Q_PROPERTY(QObject* firmwareUpgradeSettings      READ firmwareUpgradeSettings      CONSTANT)
    Q_PROPERTY(QObject* flightMapSettings            READ flightMapSettings            CONSTANT)
    Q_PROPERTY(QObject* flightModeSettings           READ flightModeSettings           CONSTANT)
    Q_PROPERTY(QObject* flyViewSettings              READ flyViewSettings              CONSTANT)
    Q_PROPERTY(QObject* gimbalControllerSettings     READ gimbalControllerSettings     CONSTANT)
    Q_PROPERTY(QObject* mapsSettings                 READ mapsSettings                 CONSTANT)
    Q_PROPERTY(QObject* offlineMapsSettings          READ offlineMapsSettings          CONSTANT)
    Q_PROPERTY(QObject* planViewSettings             READ planViewSettings             CONSTANT)
    Q_PROPERTY(QObject* positionReceiverSettings     READ positionReceiverSettings     CONSTANT)
    Q_PROPERTY(QObject* remoteIDSettings             READ remoteIDSettings             CONSTANT)
    Q_PROPERTY(QObject* rtkSettings                  READ rtkSettings                  CONSTANT)
    Q_PROPERTY(QObject* unitsSettings                READ unitsSettings                CONSTANT)
    Q_PROPERTY(QObject* ntripSettings                READ ntripSettings                CONSTANT)
    Q_PROPERTY(QObject* gpsCorrectionSettings        READ gpsCorrectionSettings        CONSTANT)
    Q_PROPERTY(QObject* videoSettings                READ videoSettings                CONSTANT)
    Q_PROPERTY(QObject* mavlinkSettings              READ mavlinkSettings              CONSTANT)
    Q_PROPERTY(QObject* joystickManagerSettings      READ joystickManagerSettings      CONSTANT)
    Q_PROPERTY(QObject* logManagerSettings           READ logManagerSettings           CONSTANT)
    Q_PROPERTY(QObject* logViewerSettings            READ logViewerSettings            CONSTANT)
    Q_PROPERTY(QObject* viewer3DSettings             READ viewer3DSettings             CONSTANT)
    // clang-format on

public:
    SettingsManager(QObject* parent = nullptr);
    ~SettingsManager();

    static SettingsManager* instance();

    void init();

    /// Allows for overriding the meta data before the fact is created.
    ///     @param settingsGroup - QSettings group which contains this item
    ///     @param metaData - MetaData for setting fact
    ///     @param userVisible - true: Setting should be visible in ui, false: Setting should not be shown in ui (default value will be used as value)
    static void adjustSettingMetaData(const QString& settingsGroup, FactMetaData& metaData, bool& userVisible);

    /// Registers a custom build settings group so QML can access it as
    /// QGroundControl.settingsManager.<accessorName>. Called from a
    /// QGCCorePlugin::registerCustomSettings override. The accessor name must be the
    /// camelCase form of the group's SettingsGroup.json stem plus "Settings"
    /// (e.g. Custom.SettingsGroup.json -> "customSettings") so the generated settings
    /// pages resolve to the same name. Takes ownership of the group; a rejected group is deleted.
    void registerCustomSettingsGroup(const QString& accessorName, SettingsGroup* group);

    ADSBVehicleManagerSettings* adsbVehicleManagerSettings() const;
    APMMavlinkStreamRateSettings* apmMavlinkStreamRateSettings() const;
    AppSettings* appSettings() const;
    AutoConnectSettings* autoConnectSettings() const;
    BatteryIndicatorSettings* batteryIndicatorSettings() const;
    CameraSettings* cameraSettings() const;
    MavlinkActionsSettings* mavlinkActionsSettings() const;
    FirmwareUpgradeSettings* firmwareUpgradeSettings() const;
    FlightMapSettings* flightMapSettings() const;
    FlightModeSettings* flightModeSettings() const;
    FlyViewSettings* flyViewSettings() const;
    GimbalControllerSettings* gimbalControllerSettings() const;
    MapsSettings* mapsSettings() const;
    OfflineMapsSettings* offlineMapsSettings() const;
    PlanViewSettings* planViewSettings() const;
    PositionReceiverSettings* positionReceiverSettings() const;
    RemoteIDSettings* remoteIDSettings() const;
    RTKSettings* rtkSettings() const;
    UnitsSettings* unitsSettings() const;
    NTRIPSettings* ntripSettings() const;
    GPSCorrectionSettings* gpsCorrectionSettings() const;
    VideoSettings* videoSettings() const;
    MavlinkSettings* mavlinkSettings() const;
    JoystickManagerSettings* joystickManagerSettings() const;
    LogManagerSettings* logManagerSettings() const;
    LogViewerSettings* logViewerSettings() const;
    Viewer3DSettings* viewer3DSettings() const;

private:
    void _loadSettingsFiles();

    ADSBVehicleManagerSettings* _adsbVehicleManagerSettings = nullptr;
    APMMavlinkStreamRateSettings* _apmMavlinkStreamRateSettings = nullptr;
    AppSettings* _appSettings = nullptr;
    AutoConnectSettings* _autoConnectSettings = nullptr;
    BatteryIndicatorSettings* _batteryIndicatorSettings = nullptr;
    CameraSettings* _cameraSettings = nullptr;
    MavlinkActionsSettings* _mavlinkActionsSettings = nullptr;
    FirmwareUpgradeSettings* _firmwareUpgradeSettings = nullptr;
    FlightMapSettings* _flightMapSettings = nullptr;
    FlightModeSettings* _flightModeSettings = nullptr;
    FlyViewSettings* _flyViewSettings = nullptr;
    GimbalControllerSettings* _gimbalControllerSettings = nullptr;
    MapsSettings* _mapsSettings = nullptr;
    OfflineMapsSettings* _offlineMapsSettings = nullptr;
    PlanViewSettings* _planViewSettings = nullptr;
    PositionReceiverSettings* _positionReceiverSettings = nullptr;
    RemoteIDSettings* _remoteIDSettings = nullptr;
    RTKSettings* _rtkSettings = nullptr;
    UnitsSettings* _unitsSettings = nullptr;
    NTRIPSettings* _ntripSettings = nullptr;
    GPSCorrectionSettings* _gpsCorrectionSettings = nullptr;
    VideoSettings* _videoSettings = nullptr;
    MavlinkSettings* _mavlinkSettings = nullptr;
    JoystickManagerSettings* _joystickManagerSettings = nullptr;
    LogManagerSettings* _logManagerSettings = nullptr;
    LogViewerSettings* _logViewerSettings = nullptr;
    Viewer3DSettings* _viewer3DSettings = nullptr;

    QMap<QString, QMap<QString, QJsonObject>> _settingsFileOverrides;  // groupName:settingName:metaDataObject

    static constexpr int kSettingsFileVersion = 1;
    static constexpr const char* kSettingsFileType = "Settings";
    static constexpr const char* kJsonGroupsObjectKey = "groups";
    static constexpr const char* kJsonVisibleKey = "visible";
    static constexpr const char* kJsonForceRawValueKey = "forceRawValue";
};
