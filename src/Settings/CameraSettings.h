#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "SettingsGroup.h"

/// How the shutter takes photos, shared by the cameras of all vehicles
class CameraSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
public:
    CameraSettings(QObject* parent = nullptr);
    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(photoCaptureMode)
    DEFINE_SETTINGFACT(photoLapse)
    DEFINE_SETTINGFACT(photoLapseCount)
};
