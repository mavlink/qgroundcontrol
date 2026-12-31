#pragma once

#include "BaseClasses/VehicleTest.h"

class VehicleComponent;

class BetaflightSafetyComponentTest : public VehicleTest
{
    Q_OBJECT

public:
    explicit BetaflightSafetyComponentTest(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_BETAFLIGHT);
    }

private slots:
    void _setupHasSafetyPage();
    void _safetyPageProperties();
    void _summaryFollowsParameters();

private:
    VehicleComponent* _safetyComponent() const;
};
