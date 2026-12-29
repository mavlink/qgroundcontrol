#pragma once

#include "Bluetooth/Support/BluetoothTestBase.h"

class BluetoothConfigurationTest : public BluetoothTestBase
{
    Q_OBJECT

private slots:
    void _testConstruction();
    void _testCopyConstruction();
    void _testFactoryCreateAndDuplicate();
    void _testModeGetSet();
    void _testBleUuidGetSet();
    void _testBluetoothAvailabilityConsistency();
    void _testSettingsRoundtrip();
    void _testSelectAdapterInvalidAddress();
    void _testBleAddressRotationUpdatesSelectedDevice();
    void _testAdapterDiscoverablePropertyMeta();
    void _testDestroyDuringAsyncRefresh();
    void _testDiscoveryModes_data();
    void _testDiscoveryModes();
    void _testPartialDeviceUpdates();
    void _testCancelledScanPermission();
    void _testScanPowerUp_data();
    void _testScanPowerUp();
    void _testSetDeviceInfoSelectsUnscannedDevice();
};
