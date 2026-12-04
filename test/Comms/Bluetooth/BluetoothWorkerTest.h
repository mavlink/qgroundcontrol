#pragma once

#include "UnitTest.h"

class BluetoothLink;
class BluetoothLinkTestWorker;

class BluetoothWorkerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void init() override;

    void _testFactoryCreatesClassicWorker();
    void _testFactoryCreatesBleWorker();
    void _testLinkWorkerThreadAffinity_data();
    void _testLinkWorkerThreadAffinity();
    void _testInitialState();
    void _testWriteEmptyDataEmitsNothing();
    void _testWriteWhileDisconnectedEmitsError();
    void _testConnectWhileConnectedWarns();
    void _testDisconnectResetsReconnectState();
    void _testClassicServiceSelection_data();
    void _testClassicServiceSelection();
    void _testClassicFailedAttemptDisconnectsOnce_data();
    void _testClassicFailedAttemptDisconnectsOnce();
    void _testPermissionDefersConnectionUntilGranted_data();
    void _testPermissionDefersConnectionUntilGranted();
    void _testPermissionDeniedTerminatesConnection();
    void _testCanceledPermissionDoesNotConnect_data();
    void _testCanceledPermissionDoesNotConnect();
    void _testDestroyUninitializedLink_data();
    void _testDestroyUninitializedLink();
    void _testDestroyConnectedLinkReleasesWorker_data();
    void _testDestroyConnectedLinkReleasesWorker();
    void _testClassicSocketErrorHasDescription();
    void _testDestroyClassicWorker();
    void _testDestroyBleWorker();

private:
    /// Replaces the link's worker with a fake and leaves a permission request outstanding.
    BluetoothLinkTestWorker* _installTestWorker(BluetoothLink& link, bool threaded = false);
    void _addWorkerThreadingRows();
};
