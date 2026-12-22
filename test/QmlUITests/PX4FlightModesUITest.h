#pragma once

#include "VehicleConfigUITestBase.h"

class MockLink;

/// UI tests for the PX4 Flight Modes setup page with a PX4 MockLink vehicle connected
class PX4FlightModesUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

private slots:
    void _overlappingSwitchesWarned();
    void _selectingButtonsClearsModeChannel();
    void _assignedFilterHidesUnassignedSwitches();
    void _releasedModeButtonKeepsSlot();

private:
    /// Sends RC_CHANNELS with channel 7 at \a pwm and the other channels at rest
    static void _sendChannel7(MockLink* mockLink, uint16_t pwm);
};
