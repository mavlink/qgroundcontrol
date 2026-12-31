#pragma once

#include "BaseClasses/MissionTest.h"

class PlanViewSettings;
class TransectStyleComplexItem;

/// Base class for all TransectStyleComplexItem unit tests
class TransectStyleComplexItemTestBase : public OfflineMissionTest
{
    Q_OBJECT

protected:
    void init() override;
    void cleanup() override;

    void _checkTransects(TransectStyleComplexItem& item, int count, const QList<MAV_CMD>& fullTransect);
    void _checkItemGeneration(TransectStyleComplexItem& item, bool imagesInTurnaround, bool hasTurnaround, bool useConditionGate, const QList<MAV_CMD>& expectedCommands);

    Vehicle* _controllerVehicle = nullptr;
    PlanViewSettings* _planViewSettings = nullptr;
};
