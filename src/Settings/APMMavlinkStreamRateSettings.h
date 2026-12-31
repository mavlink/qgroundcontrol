#pragma once

#include <cstdint>

#include "MAVLinkEnums.h"
#include "SettingsGroup.h"

class APMMavlinkStreamRateSettings : public SettingsGroup
{
    Q_OBJECT

public:
    APMMavlinkStreamRateSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(streamRateRawSensors)
    DEFINE_SETTINGFACT(streamRateExtendedStatus)
    DEFINE_SETTINGFACT(streamRateRCChannels)
    DEFINE_SETTINGFACT(streamRatePosition)
    DEFINE_SETTINGFACT(streamRateExtra1)
    DEFINE_SETTINGFACT(streamRateExtra2)
    DEFINE_SETTINGFACT(streamRateExtra3)

signals:
    void streamRateChanged(MAV_DATA_STREAM stream, uint16_t rate);
};
