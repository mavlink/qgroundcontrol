#pragma once

#include "Bluetooth/Support/BluetoothTestBase.h"

class BluetoothLiveAdapterTest : public BluetoothTestBase
{
    Q_OBJECT

private slots:
    void _testLiveAdapterSelectionAndState();
    void _testLiveAdapterQueryApis();
    void _testLiveScanLifecycle();
};
