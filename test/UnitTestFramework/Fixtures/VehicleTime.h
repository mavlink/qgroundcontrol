#pragma once

#include <chrono>

#include <QtCore/QCoreApplication>

#include "ManualScheduler.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "UnitTestBase.h"
#include "VehicleLinkManager.h"

namespace TestFixtures {

/// Mock vehicles can outlive the test body. Keep the clock alive until the controller is destroyed.
template <typename Controller>
ManualScheduler& useManualClock(Controller& controller)
{
    auto* const clock = new ManualScheduler(&controller);
    controller.setScheduler(*clock);
    return *clock;
}

inline void deliverPendingMessages(MockLink& link)
{
    link.waitForWorkerIdle();
    QCoreApplication::sendPostedEvents();
}

inline void silenceLink(MockLink& link)
{
    link.setCommLost(true);
    // A heartbeat sent before the flag took effect must not restore the link after the timeout.
    deliverPendingMessages(link);
}

inline bool loseSingleLink(VehicleLinkManager& links, MockLink& link)
{
    silenceLink(link);
    auto& clock = useManualClock(links);
    return clock.advanceBy(std::chrono::seconds(4)) && links.communicationLost();
}

/// Deliver the worker's reply (including IN_PROGRESS) before expiring each unanswered attempt.
inline bool expireAckWindows(ManualScheduler& clock, MockLink& link, MAV_CMD command, int windows)
{
    for (int attempt = 1; attempt <= windows; ++attempt) {
        if (!UnitTestBase::waitForCondition([&] { return link.receivedMavCommandCount(command, MAV_COMP_ID_AUTOPILOT1) == attempt; }, TestTimeout::shortMs(), u"command attempt")) {
            return false;
        }
        deliverPendingMessages(link);
        if (!clock.advanceBy(MavCommandQueue::kAckTimeout) || !clock.advanceToNext(MavCommandQueue::kResponseCheckInterval)) {
            return false;
        }
    }
    return true;
}

/// Timeout checks for the requested message start at the ACK and run on subsequent inbound traffic.
inline bool expireMessageWait(ManualScheduler& clock, MavCommandQueue& queue)
{
    return UnitTestBase::waitForCondition([&] { return !queue.isPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE); }, TestTimeout::shortMs(), u"request ACK") &&
        clock.advanceBy(std::chrono::milliseconds(1001));
}

}  // namespace TestFixtures
