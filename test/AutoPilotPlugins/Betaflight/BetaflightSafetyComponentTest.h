#pragma once

#include "BaseClasses/VehicleTest.h"

class VehicleComponent;

class BetaflightSafetyComponentTest : public VehicleTestBetaflight
{
    Q_OBJECT

private slots:
    void _setupHasSafetyPage();
    void _safetyPageProperties();
    void _summaryFollowsParameters();

private:
    VehicleComponent* _safetyComponent() const;
};
