#pragma once

#include "GPSConnectionErrors.h"
#include "UnitTest.h"

namespace GPSTest {

class ScriptedReceiverWorker;

}

class GPSReceiver;

class GPSReceiverConnectionPolicyTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _detectionHistory();
    void _expiredDetectionHistory();
    void _refusedConsentPausesRetries();
    void _retainedSurveyPausesRetries();
    void _connectionDiagnostics();
    void _switchReceiverClearsDiagnostics();
    void _retryNow();
    void _lostConnectionRetriesWithBackoff();
    void _observerActsOnLoss_data();
    void _observerActsOnLoss();
    void _observerReplacesDuringReport_data();
    void _observerReplacesDuringReport();
    void _observerReplacesReadyReceiver();
    void _observerConnectsDuringShutdown();
    void _labelsFollowLostSessionOnce();
    void _connectConfiguredValidationErrors_data();
    void _connectConfiguredValidationErrors();
    void _changedBase();
    void _configurationChangeCancelsRetry_data();
    void _configurationChangeCancelsRetry();
    void _sessionEndMessages_data();
    void _sessionEndMessages();
    void _pollingTicksReceiver();
#ifndef QGC_NO_SERIAL_LINK
    void _serialDetectionHistory();
    void _observerDisconnectsDuringScan();
    void _surveyUsbIdentity();
    void _surveyAfterUsbReconnect_data();
    void _surveyAfterUsbReconnect();
    void _discoveryWaitsAndReconnects();
    void _recycledPort_data();
    void _recycledPort();
    void _savedReceiverReplacesDiscovery_data();
    void _savedReceiverReplacesDiscovery();
    void _discoveryReplacesClearedReceiver();
    void _excludedPorts_data();
    void _excludedPorts();
    void _retryBacksOffAndRespectsReservations();
    void _compositeReceiverSelection_data();
    void _compositeReceiverSelection();
    void _disconnectPausesAutomaticConnection();
    void _savedSerialWaitsForReturningPort_data();
    void _savedSerialWaitsForReturningPort();
    void _savedStableNameFindsRepluggedPort_data();
    void _savedStableNameFindsRepluggedPort();
    void _waitingMessageNamesPort_data();
    void _waitingMessageNamesPort();
    void _userConnectAsksForAccess();
    void _userConnectAsksForDeviceWithoutAccess();
    void _otherNameOfPortKeepsReconnecting();
    void _retryOfListedPortBacksOff();
    void _discoveryPassesOverReceiverWithoutAccess_data();
    void _discoveryPassesOverReceiverWithoutAccess();
    void _discoveryUsesSavedManufacturer_data();
    void _discoveryUsesSavedManufacturer();
#endif

private:
    void _failSession(GPSTest::ScriptedReceiverWorker* worker, GPSConnectionError error, const QString& log = QStringLiteral("session ended"), const QString& detail = {});
    static bool _retryPending(const GPSReceiver& receiver);
};
