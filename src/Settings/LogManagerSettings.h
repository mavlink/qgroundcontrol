#pragma once

#include "SettingsGroup.h"

class LogManagerSettings : public SettingsGroup
{
    Q_OBJECT

public:
    LogManagerSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(diskLoggingEnabled)
    DEFINE_SETTINGFACT(diskLoggingMaxFileSizeMB)
    DEFINE_SETTINGFACT(diskLoggingMaxBackupFiles)
    DEFINE_SETTINGFACT(saveFormat)
};
