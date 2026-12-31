#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QVariantList>

class ComplexMissionItem;
class PlanCreator;
class PlanMasterController;
class Vehicle;

namespace MissionPlanningDefaults {

QVariantList complexMissionItemNames(Vehicle* vehicle);
QList<PlanCreator*> planCreators(PlanMasterController* planMasterController);
ComplexMissionItem* createComplexMissionItem(const QString& complexItemType, PlanMasterController* masterController, bool flyView, const QString& kmlOrShpFile = QString());

}  // namespace MissionPlanningDefaults
