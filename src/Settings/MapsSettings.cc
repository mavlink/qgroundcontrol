#include "MapsSettings.h"

#include <QtCore/QSettings>

DECLARE_SETTINGGROUP(Maps, "Maps")
{
    // Move deprecated keys to new location

    static constexpr const char* kMaxDiskCacheKey = "MaxDiskCache";

    QSettings deprecatedSettings;
    QSettings newSettings;

    newSettings.beginGroup(_settingsGroup);
    if (deprecatedSettings.contains(kMaxDiskCacheKey)) {
        uint32_t maxDiskCache = deprecatedSettings.value(kMaxDiskCacheKey, 1024).toUInt();
        deprecatedSettings.remove(kMaxDiskCacheKey);
        newSettings.setValue("maxCacheDiskSize", maxDiskCache);
    }
}

DECLARE_SETTINGSFACT(MapsSettings, maxCacheDiskSize)
