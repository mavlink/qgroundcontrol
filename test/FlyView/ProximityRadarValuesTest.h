#pragma once

#include "QmlComponentTest.h"

/// Tests the ProximityRadarValues QML object against a MockLink vehicle with the
/// simulated proximity sensor ring enabled.
class ProximityRadarValuesTest : public QmlVehicleTest
{
    Q_OBJECT

private slots:
    void _testRadarValues();
};
