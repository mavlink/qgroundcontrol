#pragma once

#include "UnitTest.h"

/// The panels of the RTK Corrections settings page, loaded outside the main window: correction status and the NTRIP
/// connection and mountpoint controls.
class GPSCorrectionsPanelTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _correctionsStatusShowsStreamContent();
    void _correctionsStatusShowsVehicles();
    void _correctionsStatusShowsSelectedStream();
    void _selectedMessageRates();
    void _selectedBaseStation();
    void _sameEndpointLosesBasePosition_data();
    void _sameEndpointLosesBasePosition();
    void _ntripErrorActionRetries();
    void _cancelPendingHandshake();
    void _ntripFilterWarning();
    void _ntripConnectionActionIsIdempotent_data();
    void _ntripConnectionActionIsIdempotent();
    void _ntripMountpointLockedWhileActive();
    void _ntripLongStatusWrapsWithinPanel();
    void _ntripMountpointIsTheStreamsOwn();
    void _ntripMountpointButtonsAligned();
};
