#include "MAVLinkChannelPool.h"

#include "MAVLinkLib.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(MAVLinkChannelPoolLog, "Comms.MAVLinkChannelPool")

uint8_t MAVLinkChannelPool::allocate()
{
    static_assert(MAVLINK_COMM_NUM_BUFFERS <= std::numeric_limits<uint32_t>::digits);
    for (uint8_t channel = 0; channel < MAVLINK_COMM_NUM_BUFFERS; ++channel) {
        if (_used & (1U << channel)) {
            continue;
        }

        mavlink_reset_channel_status(channel);
        mavlink_get_channel_status(channel)->flags |= MAVLINK_STATUS_FLAG_OUT_MAVLINK1;
        _used |= (1U << channel);
        qCDebug(MAVLinkChannelPoolLog) << "Allocated channel" << channel;
        return channel;
    }

    qCWarning(MAVLinkChannelPoolLog) << "All channels reserved";
    return InvalidChannel;
}

void MAVLinkChannelPool::release(uint8_t channel)
{
    if (channel > 0 && channel < MAVLINK_COMM_NUM_BUFFERS) {
        qCDebug(MAVLinkChannelPoolLog) << "Freed channel" << channel;
        _used &= ~(1U << channel);
    }
}
