#pragma once

#include "BaseClasses/CommsTest.h"

class GPSBaseStationMapTest : public CommsTest
{
    Q_OBJECT

private slots:
    void _selectedStationAndActiveVehicle();
};
