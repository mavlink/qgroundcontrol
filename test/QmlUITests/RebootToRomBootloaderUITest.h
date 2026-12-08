#pragma once

#include "VehicleConfigUITestBase.h"

/// UI tests for the vehicle actions on the Firmware setup page, chiefly the Reboot to ROM Bootloader button, with a
/// MockLink vehicle connected
class RebootToRomBootloaderUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

private slots:
    void _vehicleActionsFollowFirmware_data();
    void _vehicleActionsFollowFirmware();
    void _buttonDisabledWhileArmed();
    void _rebootSentOnlyWhenConfirmed();
    void _vehicleGoneBeforeConfirmIsHarmless();
    void _vehicleActionsReachableAfterFirmwareDialog();

private:
    /// Opens the Firmware page with its Advanced vehicle actions showing
    void _showVehicleActions();

    /// Clicks the button and waits for its confirmation dialog
    void _openConfirmDialog();
};
