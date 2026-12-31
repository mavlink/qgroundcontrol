#include "MAVLinkLib.h"
#include "MAVLinkMessageInfo.h"

int main()
{
    const auto* heartbeat = MAVLinkMessageInfo::byId(MAVLINK_MSG_ID_HEARTBEAT);
    if (!heartbeat || heartbeat->msgid != MAVLINK_MSG_ID_HEARTBEAT || !mavlink_get_channel_status(MAVLINK_COMM_0)) {
        return 1;
    }
    if (MAVLinkMessageInfo::commandName(MAV_CMD_REQUEST_MESSAGE) != QStringLiteral("MAV_CMD_REQUEST_MESSAGE")) {
        return 2;
    }
    const auto labels = MAVLinkMessageInfo::commandLabels(UINT16_MAX);
    return labels.raw == QStringLiteral("MAV_CMD(65535)") && labels.friendly == labels.raw && labels.displayName() == labels.raw ? 0 : 3;
}
