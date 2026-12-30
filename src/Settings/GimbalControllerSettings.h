#pragma once

#include "SettingsGroup.h"

class GimbalControllerSettings : public SettingsGroup
{
    Q_OBJECT

public:
    GimbalControllerSettings(QObject* parent = nullptr);
    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(cameraVFov)
    DEFINE_SETTINGFACT(cameraHFov)
    DEFINE_SETTINGFACT(cameraSlideSpeed)
    DEFINE_SETTINGFACT(showAzimuthIndicatorOnMap)
    DEFINE_SETTINGFACT(toolbarIndicatorShowAcquireReleaseControl)
    DEFINE_SETTINGFACT(joystickButtonsSpeed)
    DEFINE_SETTINGFACT(zoomMaxSpeed)
    DEFINE_SETTINGFACT(zoomMinSpeed)
    DEFINE_SETTINGFACT(preserveYawLockOnPositionCommands)
};
