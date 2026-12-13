#pragma once

#include "UnitTest.h"

class FirmwarePluginTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _stableFirmwareNotifiedOncePerVersion_data();
    void _stableFirmwareNotifiedOncePerVersion();
    void _arduSubHasNoRtlFlightMode();
    void _apmSplineWaypointOnlyForMultiRotor_data();
    void _apmSplineWaypointOnlyForMultiRotor();
    void _pressureOffsetRepresentativeValues_data();
    void _pressureOffsetRepresentativeValues();
    void _temperatureAdjustedOffsetRepresentativeValues_data();
    void _temperatureAdjustedOffsetRepresentativeValues();
    void _pressureOffsetMonotonic();
};
