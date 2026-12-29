#pragma once

#include "UnitTest.h"

class PositionManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _sourcesShareAcceptance_data();
    void _sourcesShareAcceptance();
    void _deviceAltitudeDatum_data();
    void _deviceAltitudeDatum();
    void _registrationReplacementAndSessions_data();
    void _registrationReplacementAndSessions();
    void _registrationDuringNotification();
    void _scopedSourceRestoresSelection();
    void _producerLoss_data();
    void _producerLoss();
    void _selectionStatusMatchesPublication_data();
    void _selectionStatusMatchesPublication();
    void _automaticRejectionMatchesPublication_data();
    void _automaticRejectionMatchesPublication();
    void _automaticFailoverAndRecovery();
    void _deviceSelectionIgnoresReceiverChanges();
    void _deviceFallbackStatus();
    void _positionReceiverIsTheOnlyReceiverSource_data();
    void _positionReceiverIsTheOnlyReceiverSource();
    void _standbyReportsDoNotRepublish();
    void _consumerMaximumAge();
    void _policySelectionGates();
    void _sourceAndHealthLifetime();
    void _backendStatus();
    void _backendTimeoutPreservesFreshness_data();
    void _backendTimeoutPreservesFreshness();
    void _deviceRunsUnlessReceiverOnly();
    void _accuracyNotifiesOnlyChanges();
    void _destructionStopsDevice();
    void _compassHeading();
    void _antennaHeading();
    void _lastKnownPosition_data();
    void _lastKnownPosition();
    void _permissionGrantedLater();
    void _satellites_data();
    void _satellites();
    void _satellitesFollowDevice();
    void _deviceFixQuality_data();
    void _deviceFixQuality();
    void _qmlPositionProperties();
    void _permissionGatesPlatformSourceFactory();
    void _shutdownReleasesSources();
};
