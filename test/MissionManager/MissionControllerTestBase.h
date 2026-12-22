#pragma once

#include <memory>

#include "MissionControllerManagerTest.h"

class MissionController;
class PlanMasterController;

/// Runs a MissionController on an empty plan, for the MissionController test suites
class MissionControllerTestBase : public MissionControllerManagerTest
{
    Q_OBJECT

public:
    MissionControllerTestBase();
    ~MissionControllerTestBase() override;

protected slots:
    void cleanup() override;

protected:
    void _initForFirmwareType(MAV_AUTOPILOT firmwareType);
    void _initForVehicleType(MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType);
    void _startMasterController();

    std::unique_ptr<PlanMasterController> _masterController;
    MissionController* _missionController = nullptr;
};
