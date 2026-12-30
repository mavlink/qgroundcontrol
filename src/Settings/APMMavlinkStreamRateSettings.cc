#include "APMMavlinkStreamRateSettings.h"

DECLARE_SETTINGGROUP(APMMavlinkStreamRate, "APMMavlinkStreamRate")
{
    const auto watch = [this](Fact* fact, MAV_DATA_STREAM stream) {
        (void) connect(fact, &Fact::rawValueChanged, this, [this, stream](const QVariant& value) {
            const int rate = value.toInt();
            if (rate >= 0) {
                emit streamRateChanged(stream, static_cast<uint16_t>(rate));
            }
        });
    };
    watch(streamRateRawSensors(), MAV_DATA_STREAM_RAW_SENSORS);
    watch(streamRateExtendedStatus(), MAV_DATA_STREAM_EXTENDED_STATUS);
    watch(streamRateRCChannels(), MAV_DATA_STREAM_RC_CHANNELS);
    watch(streamRatePosition(), MAV_DATA_STREAM_POSITION);
    watch(streamRateExtra1(), MAV_DATA_STREAM_EXTRA1);
    watch(streamRateExtra2(), MAV_DATA_STREAM_EXTRA2);
    watch(streamRateExtra3(), MAV_DATA_STREAM_EXTRA3);
}

DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateRawSensors)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateExtendedStatus)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateRCChannels)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRatePosition)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateExtra1)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateExtra2)
DECLARE_SETTINGSFACT(APMMavlinkStreamRateSettings, streamRateExtra3)
