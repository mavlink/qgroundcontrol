#include "CameraSettings.h"

#include <utility>

#include <QtCore/QSettings>

DECLARE_SETTINGGROUP(Camera, "Camera")
{
    // Each camera used to save these itself, outside of any group
    QSettings settings;
    const std::pair<QString, QString> movedKeys[] = {
        {QStringLiteral("PhotoCaptureMode"), photoCaptureModeName},
        {QStringLiteral("PhotoLapse"), photoLapseName},
        {QStringLiteral("PhotoLapseCount"), photoLapseCountName},
    };
    for (const auto& [oldKey, newName] : movedKeys) {
        if (settings.contains(oldKey)) {
            settings.setValue(QStringLiteral("%1/%2").arg(_settingsGroup, newName), settings.value(oldKey));
            settings.remove(oldKey);
        }
    }
}

DECLARE_SETTINGSFACT(CameraSettings, photoCaptureMode)
DECLARE_SETTINGSFACT(CameraSettings, photoLapse)
DECLARE_SETTINGSFACT(CameraSettings, photoLapseCount)
