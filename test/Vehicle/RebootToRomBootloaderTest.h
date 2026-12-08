#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class QSignalSpy;

/// Verifies Vehicle::rebootVehicleToRomBootloader: it sends REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER, falls back
/// to the ArduPilot DFU sequence only for disarmed ArduPilot vehicles which do not support it, reports refusals and
/// stays quiet when the vehicle does not answer. Also covers the close on an accepted reboot, shared with
/// Vehicle::rebootVehicle.
class RebootToRomBootloaderTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _apmUnsupportedFallsBackToDfuSequence();
    void _apmAcceptedDoesNotFallBack();
    void _refusalIsReported_data();
    void _refusalIsReported();
    void _armedSendsNothing();
    void _noAckIsNotReported_data();
    void _noAckIsNotReported();
    void _apmArmedBeforeAckDoesNotFallBack();
    void _repeatedRequestSendsOnce();
    void _acceptedRebootKeepsLinkUntilAckDelivered_data();
    void _acceptedRebootKeepsLinkUntilAckDelivered();

private:
    void _connect(MAV_AUTOPILOT autopilot, MAV_RESULT romBootloaderResult);
    void _waitForRebootAcked();
    void _flushCommandQueue();
    static void _verifyRebootParams(const QSignalSpy& spy, int index, float param1, float param2 = 0.0f,
                                    float param3 = 0.0f, float param4 = 0.0f);
};
