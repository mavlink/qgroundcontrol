#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "ADSBVehicleManagerSettings.h"
#include "APMMavlinkStreamRateSettings.h"
#include "AppSettings.h"
#include "AutoConnectSettings.h"
#include "BatteryIndicatorSettings.h"
#include "CameraSettings.h"
#include "FirmwareUpgradeSettings.h"
#include "FlightMapSettings.h"
#include "FlightModeSettings.h"
#include "FlyViewSettings.h"
#include "GPSCorrectionSettings.h"
#include "GimbalControllerSettings.h"
#include "JoystickManagerSettings.h"
#include "JoystickSettings.h"
#include "LogManagerSettings.h"
#include "LogViewerSettings.h"
#include "MapsSettings.h"
#include "MavlinkActionsSettings.h"
#include "MavlinkSettings.h"
#include "NTRIPSavedCaster.h"
#include "NTRIPSettings.h"
#include "OfflineMapsSettings.h"
#include "PlanViewSettings.h"
#include "PositionReceiverSettings.h"
#include "RTKBaseSite.h"
#include "RTKSettings.h"
#include "RemoteIDSettings.h"
#include "SettingsManager.h"
#include "UnitsSettings.h"
#include "VideoSettings.h"

#define QGC_SETTINGS_QML_TYPE(Type) \
    struct Type##QmlType            \
    {                               \
        Q_GADGET                    \
        QML_FOREIGN(Type)           \
        QML_NAMED_ELEMENT(Type)     \
        QML_UNCREATABLE("")         \
    };

QGC_SETTINGS_QML_TYPE(ADSBVehicleManagerSettings)
QGC_SETTINGS_QML_TYPE(APMMavlinkStreamRateSettings)
QGC_SETTINGS_QML_TYPE(AppSettings)
QGC_SETTINGS_QML_TYPE(AutoConnectSettings)
QGC_SETTINGS_QML_TYPE(BaseModeDefinition)
QGC_SETTINGS_QML_TYPE(BatteryIndicatorSettings)
QGC_SETTINGS_QML_TYPE(CameraSettings)
QGC_SETTINGS_QML_TYPE(FirmwareUpgradeSettings)
QGC_SETTINGS_QML_TYPE(FlightMapSettings)
QGC_SETTINGS_QML_TYPE(FlightModeSettings)
QGC_SETTINGS_QML_TYPE(FlyViewSettings)
QGC_SETTINGS_QML_TYPE(GPSCorrectionSettings)
QGC_SETTINGS_QML_TYPE(GimbalControllerSettings)
QGC_SETTINGS_QML_TYPE(JoystickManagerSettings)
QGC_SETTINGS_QML_TYPE(JoystickSettings)
QGC_SETTINGS_QML_TYPE(LogManagerSettings)
QGC_SETTINGS_QML_TYPE(LogViewerSettings)
QGC_SETTINGS_QML_TYPE(MapsSettings)
QGC_SETTINGS_QML_TYPE(MavlinkActionsSettings)
QGC_SETTINGS_QML_TYPE(MavlinkSettings)
QGC_SETTINGS_QML_TYPE(NTRIPSettings)
QGC_SETTINGS_QML_TYPE(OfflineMapsSettings)
QGC_SETTINGS_QML_TYPE(PlanViewSettings)
QGC_SETTINGS_QML_TYPE(PositionReceiverSettings)
QGC_SETTINGS_QML_TYPE(RTKSettings)
QGC_SETTINGS_QML_TYPE(RemoteIDSettings)
QGC_SETTINGS_QML_TYPE(SettingsManager)
QGC_SETTINGS_QML_TYPE(UnitsSettings)
QGC_SETTINGS_QML_TYPE(VideoSettings)

#undef QGC_SETTINGS_QML_TYPE

struct NTRIPSavedCasterQmlType
{
    Q_GADGET
    QML_FOREIGN(NTRIPSavedCaster)
    QML_VALUE_TYPE(ntripSavedCaster)
};

struct RTKBaseSiteQmlType
{
    Q_GADGET
    QML_FOREIGN(RTKBaseSite)
    QML_VALUE_TYPE(rtkBaseSite)
};
