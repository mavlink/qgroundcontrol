#include <QtCore/QCoreApplication>

#include "MAVLinkLib.h"
#include "MavCommandQueue.h"
#include "MessageIntervalManager.h"
#include "OfflineTransport.h"
#include "RequestMessageCoordinator.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    OfflineTransport transport;
    MavCommandQueue commands(transport);
    RequestMessageCoordinator requests(&app, &commands);
    MessageIntervalManager intervals(&app, &commands, &requests);

    bool noLink = false;
    requests.requestMessage(
        [](void* data, MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failure, const mavlink_message_t&) {
            *static_cast<bool*>(data) = result == MAV_RESULT_FAILED && failure == VehicleTypes::RequestMessageFailureCommandNotAcked;
        },
        &noLink, MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG);
    if (!noLink || requests.hasPendingRequests(MAV_COMP_ID_AUTOPILOT1)) {
        return 1;
    }

    mavlink_message_t message{};
    (void) mavlink_msg_message_interval_pack(transport.id(), MAV_COMP_ID_AUTOPILOT1, &message, MAVLINK_MSG_ID_DEBUG, 200000);
    intervals.handleMessageInterval(message);
    if (intervals.getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) != 5) {
        return 2;
    }

    const auto encode = [](quint32, uint8_t, mavlink_message_t*) {};
    if (commands.sendMessage(encode) != MavCommandQueue::SendResult::NoLink) {
        return 3;
    }
    commands.stop();
    return commands.sendMessage(encode) == MavCommandQueue::SendResult::Failed ? 0 : 4;
}
