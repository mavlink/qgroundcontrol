#pragma once

#include <chrono>

#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>

#include "ManualScheduler.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "UnitTestBase.h"
#include "Vehicle.h"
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

/// Drain the queued request and all its replies before expiring an unanswered request.
/// Use only for scripted links without real-time delays.
template <typename Complete>
bool runTransfer(ManualScheduler& clock, MockLink& link, Complete complete, std::chrono::milliseconds maxDelay, int maxDeadlines)
{
    for (int step = 0;; ++step) {
        link.waitForWorkerIdle();
        QCoreApplication::processEvents(QEventLoop::AllEvents, QDeadlineTimer(TestTimeout::shortMs()));
        if (complete()) {
            return clock.pendingCount() == 0;
        }
        if (step >= maxDeadlines || !clock.advanceToNext(maxDelay)) {
            return false;
        }
    }
}

/// Process the UI's queued start command or pose acknowledgement before ticking the worker.
inline void advanceCalibration(MockLink& link, int ticks = 1)
{
    deliverPendingMessages(link);
    link.advanceCalibration(ticks);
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

inline bool advanceToResponseCheck(ManualScheduler& clock)
{
    return clock.advanceToNext(MavCommandQueue::kResponseCheckInterval, MavCommandQueue::staticMetaObject);
}

/// The queue notices the timeout on the first response check after the deadline.
inline bool expireAckWindow(ManualScheduler& clock)
{
    return clock.advanceBy(MavCommandQueue::kAckTimeout) && advanceToResponseCheck(clock);
}

/// Deliver the worker's reply (including IN_PROGRESS) before expiring each unanswered attempt.
template <typename CountAttempts>
bool expireAckWindows(ManualScheduler& clock, MockLink& link, int windows, CountAttempts countAttempts)
{
    for (int attempt = 1; attempt <= windows; ++attempt) {
        if (!UnitTestBase::waitForCondition([&] { return countAttempts() == attempt; }, TestTimeout::shortMs(), u"command attempt")) {
            return false;
        }
        deliverPendingMessages(link);
        if (!expireAckWindow(clock)) {
            return false;
        }
    }
    return true;
}

inline bool expireAckWindows(ManualScheduler& clock, MockLink& link, MAV_CMD command, int windows, int componentId = MAV_COMP_ID_AUTOPILOT1)
{
    return expireAckWindows(clock, link, windows, [&] { return link.receivedMavCommandCount(command, componentId); });
}

/// Timeout checks for the requested message start at the ACK and run on subsequent inbound traffic.
inline bool expireMessageWait(ManualScheduler& clock, Vehicle& vehicle)
{
    return UnitTestBase::waitForCondition([&] { return !vehicle.isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE); }, TestTimeout::shortMs(), u"request ACK") &&
        clock.advanceBy(std::chrono::milliseconds(1001));
}

/// A refused parameter file download consumes the first attempt, leaving the list retries.
inline bool expireParameterListRequests(ManualScheduler& clock, MockLink& link)
{
    for (int attempt = 1; attempt <= ParameterManager::kMaxInitialRequestListRetry; ++attempt) {
        if (!UnitTestBase::waitForCondition(
                [&] { return link.receivedMavlinkMessageCount(MAVLINK_MSG_ID_PARAM_REQUEST_LIST) == attempt; }, TestTimeout::mediumMs(), u"parameter list request") ||
            (clock.pendingCount() == 0) || !clock.advanceBy(ParameterManager::timings.paramRequestList)) {
            return false;
        }
    }
    return true;
}

}  // namespace TestFixtures
