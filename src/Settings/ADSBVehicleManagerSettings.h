#pragma once

#include "SettingsGroup.h"

class ADSBVehicleManagerSettings : public SettingsGroup
{
    Q_OBJECT

public:
    ADSBVehicleManagerSettings(QObject* parent = nullptr);
    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(adsbServerConnectEnabled)
    DEFINE_SETTINGFACT(adsbServerHostAddress)
    DEFINE_SETTINGFACT(adsbServerPort)
};
