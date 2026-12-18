#pragma once

#include "Bluetooth/Support/BluetoothTestBase.h"

class BluetoothWorkerTest : public BluetoothTestBase
{
    Q_OBJECT

private slots:
    void _testFactoryCreatesClassicWorker();
    void _testFactoryCreatesBleWorker();
    void _testInitialState();
    void _testWriteEmptyDataEmitsNothing();
    void _testWriteWhileDisconnectedEmitsError();
    void _testConnectWhileConnectedWarns();
    void _testDisconnectResetsReconnectState();
    void _testClassicDiscoveryTimerStopsOnFinished();
    void _testClassicDiscoveryTimerStopsOnCanceled();
    void _testClassicDiscoveryTimerStopsOnError();
    void _testStoppedClassicWorkerIgnoresLateEvents();
    void _testDestroyWorker_data();
    void _testDestroyWorker();
};
