#pragma once

#include "UnitTest.h"

/// Row definitions of the ArduPilot row pages, checked against the bundled ArduPilot parameter metadata
class APMConfigRowsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _rowParamsExistInSupportedFirmware_data();
    void _rowParamsExistInSupportedFirmware();
    void _rowVehicleFlagsAreKnown_data();
    void _rowVehicleFlagsAreKnown();
};
