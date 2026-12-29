#pragma once

#include "UnitTest.h"

class GPSReceiverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _retiredWorkerCannotUpdateReplacement();
    void _receiverPublishesGcsPosition();
    void _messageAge();
    void _delayedEpochKeepsPositionReceipt();
    void _lateSatelliteCount();
    void _fixedBaseCheck();
    void _fixedBaseOutput_data();
    void _fixedBaseOutput();
    void _fixedBaseStationHandover();
    void _fixedBaseOutputComponents();
    void _fixedBaseOutputExpiry();
    void _unexpectedConstellations_data();
    void _unexpectedConstellations();
    void _baseSourceNotSelected_data();
    void _baseSourceNotSelected();
    void _unexpectedMsmFormat_data();
    void _unexpectedMsmFormat();
    void _fixedBaseDistance_data();
    void _fixedBaseDistance();
    void _fixedBasePositionIsGcsPosition();
    void _surveyedBasePositionIsGcsPosition();
    void _workerCanOutliveManager();
    void _shutdownJoinsRetiredWorkers_data();
    void _shutdownJoinsRetiredWorkers();
    void _scriptedWorkerLifetime_data();
    void _scriptedWorkerLifetime();
    void _notificationsFollowCompletedConnection();
    void _receiverCorrectionLoss();
    void _receiverFramesAreValidated_data();
    void _receiverFramesAreValidated();
    void _logsFixTransitionsWithoutCoordinates();
    void _automaticConnection();
    void _baseCorrectionStatus_data();
    void _baseCorrectionStatus();
    void _surveyAccuracyWarning_data();
    void _surveyAccuracyWarning();
    void _surveyWarningTransitions();
    void _udpPositionOnlyReceiver_data();
    void _udpPositionOnlyReceiver();
    void _passiveForwardingRegistersCorrections_data();
    void _passiveForwardingRegistersCorrections();
    void _receivesSelectedCorrections_data();
    void _receivesSelectedCorrections();
    void _passiveInputStatus_data();
    void _passiveInputStatus();
    void _canSetUpPosition_data();
    void _canSetUpPosition();
    void _restartWaitsForEndedSessions();
    void _setsUpPositionOnce();
    void _openFailureNamesCause();
    void _outputOverflowWarning_data();
    void _outputOverflowWarning();
    void _outputOverflowAcrossSurveyCompletion();
#ifndef QGC_NO_SERIAL_LINK
    void _serialPortEntries();
    void _serialPortEntryValue_data();
    void _serialPortEntryValue();
    void _stableNamedPortsInUse();
    void _serialReservationSurvivesDelayedStop_data();
    void _serialReservationSurvivesDelayedStop();
    void _passiveSerialBaud_data();
    void _passiveSerialBaud();
    void _cancelPassiveScan();
#endif
};
