#pragma once

#include "UnitTest.h"

class GPSCorrectionManager;
class GPSCorrectionSettings;

class GPSCorrectionManagerTest : public UnitTest
{
    Q_OBJECT

    /// Configures the bound UDP input with a free port and returns it once listening, or 0. Retries a port another
    /// process takes before the input binds it.
    quint16 _listenOnUnusedPort(GPSCorrectionSettings* settings, const GPSCorrectionManager& corrections);

private slots:
    void _describesWhatTheStreamCarries();
    void _legacySatelliteCounts();
    void _referenceChanges();
    void _stationReportsFollowObservations();
    void _partialDeliveryAndRecovery();
    void _secondLossAfterPartialRecovery();
    void _disconnectDuringPartialRecovery();
    void _freshInputRestartsHoldOff();
    void _closingSourceDisarmsAlerts();
    void _lossFollowsQueuedFrames();
    void _noVehicleOutputFollowsSelection();
    void _activeLinkStatusAndShutdown();
    void _warnsWhenLinkIsTooSlow();
    void _tellsUserWhenVehiclesLoseCorrections();
    void _sourcesShareForwarder();
    void _udpOutputForwardsSelectedStream();
    void _udpOutputReportsSendFailure();
    void _udpOutputSkipsOwnInput();
    void _udpOutputSkipsHostTargets_data();
    void _udpOutputSkipsHostTargets();
    void _udpOutputEndpointChanges_data();
    void _udpOutputEndpointChanges();
    void _sourceTopologyDoesNotNotifyOnCounters();
    void _messageCountsFollowSelection();
    void _messageIntervalsUseReceiptTimes();
    void _messageRateRestartsBetweenRefreshes();
    void _messageRateForLargeBatches();
    void _udpSettingsAndShutdown();
    void _udpInputRetriesUnavailablePort();
    void _casterServesSelectedStream();
    void _casterNeedsPassword();
    void _settingsOwnRouting_data();
    void _settingsOwnRouting();
};
