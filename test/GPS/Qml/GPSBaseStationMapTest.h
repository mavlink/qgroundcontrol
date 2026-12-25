#pragma once

#include "BaseClasses/CommsTest.h"

class GPSBaseStationMapTest : public CommsTest
{
    Q_OBJECT

private slots:
    void _stationVisibility();
    void _baselineProjection();
    void _referenceChanges();
    void _linkAvailability();
    void _activeVehicleAndExpiry();
};
