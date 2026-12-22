#pragma once

#include "MissionControllerTestBase.h"

class MissionControllerHomeTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _testInsertValidityHomePositionGating();
    void _testHomePositionFromUnderwayVehicleIsNotMovable();
    void _testPlanLoadKeepsUnderwayVehicleHome_data();
    void _testPlanLoadKeepsUnderwayVehicleHome();
    void _testVehicleMissionDownloadKeepsUnderwayVehicleHome();
    void _testHomeMoveMarksPlanWithItemsChanged_data();
    void _testHomeMoveMarksPlanWithItemsChanged();
};
