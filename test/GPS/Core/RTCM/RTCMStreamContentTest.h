#pragma once

#include "UnitTest.h"

/// What a correction stream carries for an RTK rover, from its message numbers and MSM headers.
class RTCMStreamContentTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _listsObservedConstellations();
    void _countsTheSatellitesOfAnEpoch();
    void _countsOnlyObservedSatellites();
    void _repeatedObservations();
    void _repeatedMsm();
    void _legacyObservations_data();
    void _legacyObservations();
    void _interleavedStations();
    void _lateObservationAfterHandover();
    void _stationHandover();
    void _antennaHeightContinuity();
    void _stationMovement();
    void _gradualStationMovement();
    void _horizontalStationMovement();
    void _pendingStationMovement();
    void _problem_data();
    void _problem();
    void _glonassWithoutBiases_data();
    void _glonassWithoutBiases();
    void _clearStartsAgain();
};
