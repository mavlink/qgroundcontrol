#pragma once

#include "SettingsGroup.h"

class FirmwareUpgradeSettings : public SettingsGroup
{
    Q_OBJECT

public:
    FirmwareUpgradeSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(defaultFirmwareType)
    DEFINE_SETTINGFACT(apmVehicleType)
};
