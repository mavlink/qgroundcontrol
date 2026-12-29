#pragma once

#include "UnitTest.h"

/// The Bluetooth end of a receiver session, without a radio: the receiver's Bluetooth side, a session
/// whose transport runs on a thread of its own, and a worker of the application's Bluetooth links that the tests
/// script.
class GPSBluetoothLinkTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _linkCarriesBytesAndStopsItsWorker_data();
    void _linkCarriesBytesAndStopsItsWorker();
    void _queuedBytesAreNotSent();
    void _correctionsReachSilentReceiver();
    void _abandonedCommandIsNotSent_data();
    void _abandonedCommandIsNotSent();
    void _blockedWriteOnlyDelaysItsWorker();
    void _inputIsBoundedWhileSessionStalls();
    void _linkRefusesToOpen_data();
    void _linkRefusesToOpen();
    void _delayedPermission_data();
    void _delayedPermission();
    void _permissionAfterCancellation_data();
    void _permissionAfterCancellation();
    void _discoveryIsTheLinkConfiguration();
};
