#pragma once

#include "UnitTest.h"

/// The standard NMEA stream that ASCII families compose: chunking, satellite deadlines, DOP epochs and field bounds.
class GPSNMEAStreamTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _chunkingIndependence_data();
    void _chunkingIndependence();
    void _limitsReceiveToSatelliteDeadline();
    void _vdopEpoch_data();
    void _vdopEpoch();
    void _gsaHdopFallback();
    void _fixDimension_data();
    void _fixDimension();
    void _gnsEpoch_data();
    void _gnsEpoch();
    void _gnsTalkers_data();
    void _gnsTalkers();
    void _gnsScopedLoss_data();
    void _gnsScopedLoss();
    void _gnsSingleSystemLoss();
    void _gnsSwitchToSingleSystem();
    void _gnsRecovery_data();
    void _gnsRecovery();
    void _gnsCounts_data();
    void _gnsCounts();
    void _gnsReset();
    void _recoverAfterCorruptFrame();
    void _malformedFixReports_data();
    void _malformedFixReports();
    void _delayedNavigation_data();
    void _delayedNavigation();
    void _receiverClockReset();
    void _gnsFixLoss();
    void _lateNavigationFields();
    void _missingFollower();
    void _allFollowersMissing();
    void _duplicateTalkers();
    void _duplicateAccuracyTalkers_data();
    void _duplicateAccuracyTalkers();
    void _lossWhileWaiting();
    void _sameTimeRecovery_data();
    void _sameTimeRecovery();
    void _unassociatedGsa();
    void _boundedFields_data();
    void _boundedFields();
    void _positionSourceEquivalence_data();
    void _positionSourceEquivalence();
};
