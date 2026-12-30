#pragma once

#include "SettingsGroup.h"

class OfflineMapsSettings : public SettingsGroup
{
    Q_OBJECT

public:
    OfflineMapsSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()
    DEFINE_SETTINGFACT(minZoomLevelDownload)
    DEFINE_SETTINGFACT(maxZoomLevelDownload)
    DEFINE_SETTINGFACT(maxTilesForDownload)

private:
};
