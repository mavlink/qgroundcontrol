#include "CorridorScanPlanCreator.h"

#include "CorridorScanComplexItem.h"
#include "PlanMasterController.h"
#include "QGCMAVLink.h"

CorridorScanPlanCreator::CorridorScanPlanCreator(PlanMasterController* planMasterController)
    : PlanCreator(planMasterController, CorridorScanComplexItem::tr(CorridorScanComplexItem::canonicalName), QStringLiteral("/qmlimages/PlanCreator/CorridorScanPlanCreator.png"),
                  QGCMAVLink::allVehicleClasses())
{}

void CorridorScanPlanCreator::createPlan(const QGeoCoordinate& mapCenterCoord)
{
    _planMasterController->removeAll();
    VisualMissionItem* takeoffItem = _missionController->insertTakeoffItem(mapCenterCoord, -1);
    _missionController->insertComplexMissionItem(CorridorScanComplexItem::canonicalName, mapCenterCoord, -1);
    _missionController->insertLandItem(mapCenterCoord, -1);
    _missionController->setCurrentPlanViewSeqNum(takeoffItem->sequenceNumber(), true);
}
