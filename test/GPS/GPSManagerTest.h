#pragma once

#include "UnitTest.h"

class GPSManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _correctionState();
    void _positionManagerLifecycle();
    void _sourceModeMatchesSetting();
    void _connectionPolling();
    void _positionReceiverGivesGcsPosition_data();
    void _positionReceiverGivesGcsPosition();
    void _gcsSatellitesFollowReceiver();
    void _positionReceiverOnlyTakesCorrections();
    void _receiverStartsVehicleOnlyNtrip_data();
    void _receiverStartsVehicleOnlyNtrip();
    void _positionReceiverReconnects_data();
    void _positionReceiverReconnects();
    void _positionReceiverGga_data();
    void _positionReceiverGga();
    void _sharedBluetoothDiscovery();
    void _distinctReceiverEndpoints_data();
    void _distinctReceiverEndpoints();
    void _discoveryLeavesPositionReceiverDevice();
    void _startBaseAtSite();
    void _vehicleGpsTracking();
    void _vehicleEstimateTracking();
    void _groundStationGgaAltitude_data();
    void _groundStationGgaAltitude();
    void _qmlServicesAvailableBeforeInit();
};
