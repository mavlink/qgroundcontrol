#pragma once

#include "SettingsGroup.h"

class MavlinkActionsSettings : public SettingsGroup
{
    Q_OBJECT

public:
    MavlinkActionsSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(flyViewActionsFile)
    DEFINE_SETTINGFACT(joystickActionsFile)
};
