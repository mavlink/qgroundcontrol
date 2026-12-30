#include "MAVLinkLib.h"
#include "MAVLinkMessageInfo.h"

int main()
{
    const auto* heartbeat = MAVLinkMessageInfo::byId(MAVLINK_MSG_ID_HEARTBEAT);
    return heartbeat && heartbeat->msgid == MAVLINK_MSG_ID_HEARTBEAT && mavlink_get_channel_status(MAVLINK_COMM_0) ? 0 : 1;
}
