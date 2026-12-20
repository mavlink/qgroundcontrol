#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class InitialConnectTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _performTestCases_data();
    void _performTestCases();
    void _boardVendorProductId();
    void _unsupportedFirmwareWarnsAndConnects_data();
    void _unsupportedFirmwareWarnsAndConnects();
    void _notCompleteUntilSequenceFinishes();
    void _progressTracking();
    void _highLatencySkipsPlanRequests();
    void _genericAutopilotVersionFailureSkipsUnsupportedPlanTypes();
    void _multipleReconnects();
    void _rallyFailurePathDoesNotLeakCompletionHandler();
    void _subsystemFailureFallsThrough_data();
    void _subsystemFailureFallsThrough();
    void _stateRunMatrix_data();
    void _stateRunMatrix();

private:
    /// Connects a PX4 quadrotor MockLink with the given configuration, which LinkManager takes ownership of.
    /// Returns before the vehicle appears, so that the test can still set up the MockLink.
    bool _startPX4MockLink(MockConfiguration* mockConfig);
    /// Waits for the vehicle to appear, but not for its initial connect to complete.
    bool _waitForActiveVehicle();
};
