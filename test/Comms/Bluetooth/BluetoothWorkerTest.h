#pragma once

#include "Bluetooth/Support/BluetoothTestBase.h"

class BluetoothLink;

namespace BluetoothTest {

class ScriptedBluetoothWorker;

}  // namespace BluetoothTest

class BluetoothWorkerTest : public BluetoothTestBase
{
    Q_OBJECT

protected slots:
    void initTestCase() override;
    void cleanupTestCase() override;

private slots:
    void _testFactoryCreatesClassicWorker();
    void _testFactoryCreatesBleWorker();
    void _testBleWriteQueue();
    void _testPostedDataCountsAtOnce();
    void _testLinkWorkerThreadAffinity_data();
    void _testLinkWorkerThreadAffinity();
    void _testInitialState();
    void _testWriteEmptyDataEmitsNothing();
    void _testWriteWhileDisconnectedEmitsError();
    void _testConnectWhileConnectedWarns();
    void _testDisconnectStopsWorker();
    void _testLostConnectionIsNotRetried();
    void _testClassicReportsSentBytes();
    void _testClassicServiceSelection_data();
    void _testClassicServiceSelection();
    void _testClassicFailedAttemptDisconnectsOnce_data();
    void _testClassicFailedAttemptDisconnectsOnce();
    void _testPermissionDefersConnectionUntilGranted_data();
    void _testPermissionDefersConnectionUntilGranted();
    void _testPermissionDeniedTerminatesConnection();
    void _testCanceledPermissionDoesNotConnect_data();
    void _testCanceledPermissionDoesNotConnect();
    void _testCancelStartedConnection_data();
    void _testCancelStartedConnection();
    void _testDestroyUninitializedLink_data();
    void _testDestroyUninitializedLink();
    void _testDestroyConnectedLinkReleasesWorker_data();
    void _testDestroyConnectedLinkReleasesWorker();
    void _testClassicSocketErrorHasDescription();
    void _testStoppedClassicWorkerIgnoresLateEvents();
    void _testDestroyWorker_data();
    void _testDestroyWorker();

private:
    /// Replaces the link's worker with a fake.
    BluetoothTest::ScriptedBluetoothWorker* _installTestWorker(BluetoothLink& link, bool threaded = false);
    void _addWorkerThreadingRows();
};
