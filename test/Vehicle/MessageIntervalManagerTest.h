#pragma once

#include "BaseClasses/VehicleTest.h"

/// Tests MessageIntervalManager: which SET_MESSAGE_INTERVAL refusals it remembers, how it queues requests,
/// and how it confirms accepted rates. Also tests the rates PID tuning requests through it.
class MessageIntervalManagerTest : public VehicleTestNoInitialConnect
{
    Q_OBJECT

public:
    explicit MessageIntervalManagerTest(QObject* parent = nullptr)
        : VehicleTestNoInitialConnect(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_INVALID);
    }

private slots:
    void _onlyRefusalsRemembered_data();
    void _onlyRefusalsRemembered();
    void _refusedRateOtherRateRequested();
    void _refusedRateRetriedOnRequest();
    void _refusedRateSkippedInQueue();
    void _acceptedRateRequestedAgain();
    void _acceptedRateConfirmed_data();
    void _acceptedRateConfirmed();
    void _rateChangedDuringQueryConfirmedAgain();
    void _acceptedRatesConfirmedOneAtATime();
    void _failedIntervalQueryNotRepeated();
    void _overlappingRefusalsRemembered();
    void _refusalAfterLostAckNotRemembered();
    void _duplicatedRefusalNotRemembered();
    void _queueContinuesAfterLostAck();
    void _notSentAgainOnHighLatencyLink();
    void _repeatedRequestsCoalesced();
    void _componentsQueuedSeparately();
    void _ardupilotRefusedRatesNotRequestedOnReinit();
    void _pidTuningRates_data();
    void _pidTuningRates();
    void _pidTuningRatesDespiteLostRequest();

private:
    /// Calls setMessageRate() and waits for its SET_MESSAGE_INTERVAL to be acked
    void _setMessageRate(Vehicle* vehicle, uint16_t msgId, int32_t rate = 1);

    /// Expects count tries of a SET_MESSAGE_INTERVAL to go unanswered. Finish with _verifyUnanswered().
    void _expectUnanswered(const QString& messageName, int count);
    void _verifyUnanswered(int count);

    /// Waits for no SET_MESSAGE_INTERVAL to be pending, then clears MockLink's command counts
    void _waitIdle(Vehicle* vehicle);
};
