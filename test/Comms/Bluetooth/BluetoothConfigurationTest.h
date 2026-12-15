#pragma once

#include "UnitTest.h"

class BluetoothConfigurationTest : public UnitTest
{
    Q_OBJECT

private slots:
    void init() override;

    void _testConstruction();
    void _testCopyConstruction();
    void _testFactoryCreateAndDuplicate();
    void _testModeGetSet();
    void _testBleUuidGetSet();
    void _testBluetoothAvailabilityConsistency();
    void _testSettingsRoundtrip();
    void _testSelectAdapterInvalidAddress();
    void _testBleAddressRotationUpdatesSelectedDevice();
    void _testClassicDiscoveryWithZeroRssiIsListed();
    void _testBleDiscoveryWithZeroRssiIsListed();
    void _testBleDiscoveryWithUnknownCoreConfigIsListed();
    void _testAdapterDiscoverablePropertyMeta();
    void _testDestroyDuringAsyncRefresh();
    void _testDiscoveryModes_data();
    void _testDiscoveryModes();
    void _testCancelledScanPermission();
    void _testSetDeviceInfoSelectsUnscannedDevice();
};
