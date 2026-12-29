#pragma once

#include "UnitTest.h"

/// The Position Receiver section of the GNSS Receiver settings, over settings of its own and a scripted receiver that
/// follows them, and the position receiver's status in the GPS indicator's drop-down.
class GPSPositionReceiverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _showsConnectionOnceInUse();
    void _bluetoothDeviceChoice();
    void _bluetoothDiscoveryEntries_data();
    void _bluetoothDiscoveryEntries();
    void _narrowBluetoothPicker();
    void _bluetoothSelectionDuringScan_data();
    void _bluetoothSelectionDuringScan();
    void _bluetoothScanResult();
    void _sharedBluetoothDiscovery();
    void _forgetsSavedDevice();
    void _connectsAndDisconnectsFromSection();
    void _switchProtocolClearsDisplayedSolution();
    void _setsUpPositionAfterConfirmation();
    void _settingsDuringReconnect_data();
    void _settingsDuringReconnect();
    void _dropDownShowsStatusWhileInUse();
};
