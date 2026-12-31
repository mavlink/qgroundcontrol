#include "TransectStyleComplexItemTestBase.h"

#include <algorithm>

#include "MissionItem.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "SettingsManager.h"
#include "TransectStyleComplexItem.h"

void TransectStyleComplexItemTestBase::init()
{
    OfflineMissionTest::init();

    _planViewSettings = SettingsManager::instance()->planViewSettings();
    _controllerVehicle = planController()->controllerVehicle();
}

void TransectStyleComplexItemTestBase::cleanup()
{
    _planViewSettings = nullptr;
    _controllerVehicle = nullptr;

    OfflineMissionTest::cleanup();
}

void TransectStyleComplexItemTestBase::_checkTransects(TransectStyleComplexItem& item, int count, const QList<MAV_CMD>& fullTransect)
{
    for (bool hasTurnaround : {false, true}) {
        for (bool useConditionGate : {false, true}) {
            QList<MAV_CMD> transect = fullTransect;
            if (!hasTurnaround) {
                transect.removeFirst();
                transect.removeLast();
            }
            if (!useConditionGate) {
                std::replace(transect.begin(), transect.end(), MAV_CMD_CONDITION_GATE, MAV_CMD_NAV_WAYPOINT);
            }
            QList<MAV_CMD> expectedCommands;
            for (int i = 0; i < count; ++i) {
                expectedCommands.append(transect);
            }
            QVERIFY_NO_FAILURE(_checkItemGeneration(item, false, hasTurnaround, useConditionGate, expectedCommands));
        }
    }
}

void TransectStyleComplexItemTestBase::_checkItemGeneration(TransectStyleComplexItem& item, bool imagesInTurnaround, bool hasTurnaround, bool useConditionGate,
                                                            const QList<MAV_CMD>& expectedCommands)
{
    item.turnAroundDistance()->setRawValue(hasTurnaround ? 50 : 0);
    item.cameraTriggerInTurnAround()->setRawValue(imagesInTurnaround);
    _planViewSettings->useConditionGate()->setRawValue(useConditionGate);
    QList<MissionItem*> items;
    item.appendMissionItems(items, this);
    QCOMPARE(items.size(), expectedCommands.size());
    for (qsizetype i = 0; i < items.size(); ++i) {
        QCOMPARE(items[i]->command(), expectedCommands[i]);
    }
}
