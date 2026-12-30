#pragma once

#include "MavCommandQueue.h"
#include "MockLink.h"

namespace TestFixtures {

struct MavCommandCase
{
    MAV_CMD command;
    MAV_RESULT expectedCommandResult;
    bool expectInProgressResult;
    VehicleTypes::MavCmdResultFailureCode_t expectedFailureCode;
    int expectedSendCount;

    int ackTimeouts() const { return expectedFailureCode == VehicleTypes::MavCmdResultFailureNoResponseToCommand ? expectedSendCount : expectedSendCount - 1; }
};

inline constexpr MavCommandCase kMavCommandCases[] = {
    {MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED, MAV_RESULT_ACCEPTED, false, VehicleTypes::MavCmdResultCommandResultOnly, 1},
    {MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_FAILED, MAV_RESULT_FAILED, false, VehicleTypes::MavCmdResultCommandResultOnly, 1},
    {MockLink::MAV_CMD_MOCKLINK_SECOND_ATTEMPT_RESULT_ACCEPTED, MAV_RESULT_ACCEPTED, false, VehicleTypes::MavCmdResultCommandResultOnly, 2},
    {MockLink::MAV_CMD_MOCKLINK_SECOND_ATTEMPT_RESULT_FAILED, MAV_RESULT_FAILED, false, VehicleTypes::MavCmdResultCommandResultOnly, 2},
    {MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, MAV_RESULT_FAILED, false, VehicleTypes::MavCmdResultFailureNoResponseToCommand, MavCommandQueue::kMaxRetryCount},
    {MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE_NO_RETRY, MAV_RESULT_FAILED, false, VehicleTypes::MavCmdResultFailureNoResponseToCommand, 1},
    {MockLink::MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_ACCEPTED, MAV_RESULT_ACCEPTED, true, VehicleTypes::MavCmdResultCommandResultOnly, 1},
    {MockLink::MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_FAILED, MAV_RESULT_FAILED, true, VehicleTypes::MavCmdResultCommandResultOnly, 1},
    {MockLink::MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_NO_ACK, MAV_RESULT_FAILED, true, VehicleTypes::MavCmdResultFailureNoResponseToCommand, 1},
};

}  // namespace TestFixtures
