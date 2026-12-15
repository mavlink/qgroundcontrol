#pragma once

#include "NTRIP/Support/NTRIPTestBase.h"

class NTRIPManagerTest : public GPSTest::NTRIPTestBase
{
    Q_OBJECT

private slots:
    void _casterChangeClearsListAndPendingFetch();
    void _version1CasterIsRemembered();
    void _savedVersion1CasterIsAskedInThatFormAtOnce();
    void _stopFromIdleIsNoop();
    void _transportFactory();
    void _stopCancelsDeferredSettings_data();
    void _stopCancelsDeferredSettings();
    void _newSessionRetryBudget_data();
    void _newSessionRetryBudget();
    void _plaintextCredentialWarningIsVisibleState_data();
    void _plaintextCredentialWarningIsVisibleState();
    void _certificatePinWriteBackKeepsConnection();
    void _optingOutForgetsCertificatePin_data();
    void _optingOutForgetsCertificatePin();
    void _reconnectGivesUpAfterAttemptCeiling();
    void _reconnectCancelStopsTimer();
    void _reconnectBackoffResetsOnCorrections();
    void _correctionLossDuringRetry();
    void _reconnectWaitsForNetworkAtFailure();
    void _reconnectWaitsWhenNetworkLostDuringBackoff();
    void _loopbackCasterBypassesNetworkGate_data();
    void _loopbackCasterBypassesNetworkGate();
    void _waitingStatusObserverCanStopManager();
    void _duplicateTransportErrorsScheduleOneRetry();
    void _retiredTransportErrorCannotAffectNewSession();
    void _retryPolicy_data();
    void _retryPolicy();
    void _retryAfterCorrections_data();
    void _retryAfterCorrections();
    void _httpRetryPolicy_data();
    void _httpRetryPolicy();
    void _retryPublicationSuperseded();
    void _missingMountpointDoesNotStartTransport();
    void _correctionIngressKeepsSessionAndIdentity();
    void _ggaSettingsUseInjectedProviders();
    void _waitingForFirstCorrections();
    void _mountpointChangeReplacesStream();
    void _messageFilter_data();
    void _messageFilter();
    void _unmatchedFilterPreview();
    void _filterChangesWhileStreaming();
    void _transportDiagnosticsReachManager();
    void _statusCallbackStopsTransition();
    void _connectedCallbackStopsTransition();
};
