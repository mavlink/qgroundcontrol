#pragma once

#include "UnitTest.h"

class FirmwarePluginTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _autopilotPlugin_data();
    void _autopilotPlugin();
    void _offlineCapabilitiesFollowFirmwareAndVehicleClass();
    void _missionCurrentCommandSupport();
    void _flightCustomVersion();
    void _stableFirmwareNotifiedOncePerVersion_data();
    void _stableFirmwareNotifiedOncePerVersion();
    void _minimumSupportedVersionWarning_data();
    void _minimumSupportedVersionWarning();
    void _guidedActionFlightModes_data();
    void _guidedActionFlightModes();
    void _arduSubHasNoRtlFlightMode();
    void _apmSplineWaypointOnlyForMultiRotor_data();
    void _apmSplineWaypointOnlyForMultiRotor();
    void _pressureOffsetRepresentativeValues_data();
    void _pressureOffsetRepresentativeValues();
    void _temperatureAdjustedOffsetRepresentativeValues_data();
    void _temperatureAdjustedOffsetRepresentativeValues();
    void _pressureOffsetMonotonic();
    void _successiveParameterRenames();
    void _apmRemapEntriesAreStraightRenames_data();
    void _apmRemapEntriesAreStraightRenames();
};
