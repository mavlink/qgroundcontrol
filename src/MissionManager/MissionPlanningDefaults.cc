#include "MissionPlanningDefaults.h"

#include <QtCore/QVariantMap>

#include "BlankPlanCreator.h"
#include "CorridorScanComplexItem.h"
#include "CorridorScanPlanCreator.h"
#include "FixedWingLandingComplexItem.h"
#include "StructureScanComplexItem.h"
#include "StructureScanPlanCreator.h"
#include "SurveyComplexItem.h"
#include "SurveyPlanCreator.h"
#include "VTOLLandingComplexItem.h"
#include "Vehicle.h"

namespace MissionPlanningDefaults {

QVariantList complexMissionItemNames(Vehicle* vehicle)
{
    const auto makeEntry = [](const char* canonical, const QString& translated) {
        return QVariantMap{{QStringLiteral("canonicalName"), QString::fromUtf8(canonical)}, {QStringLiteral("translatedName"), translated}};
    };

    // Landing patterns have a dedicated button.
    QVariantList items;
    items.append(makeEntry(SurveyComplexItem::canonicalName, SurveyComplexItem::tr(SurveyComplexItem::canonicalName)));
    items.append(makeEntry(CorridorScanComplexItem::canonicalName, CorridorScanComplexItem::tr(CorridorScanComplexItem::canonicalName)));
    if (vehicle && (vehicle->multiRotor() || vehicle->vtol())) {
        items.append(makeEntry(StructureScanComplexItem::canonicalName, StructureScanComplexItem::tr(StructureScanComplexItem::canonicalName)));
    }
    return items;
}

QList<PlanCreator*> planCreators(PlanMasterController* planMasterController)
{
    return {
        new SurveyPlanCreator(planMasterController),
        new CorridorScanPlanCreator(planMasterController),
        new StructureScanPlanCreator(planMasterController),
        new BlankPlanCreator(planMasterController),
    };
}

ComplexMissionItem* createComplexMissionItem(const QString& complexItemType, PlanMasterController* masterController, bool flyView, const QString& kmlOrShpFile)
{
    if (complexItemType == SurveyComplexItem::canonicalName || complexItemType == SurveyComplexItem::jsonComplexItemTypeValue) {
        return new SurveyComplexItem(masterController, flyView, kmlOrShpFile);
    }
    if (complexItemType == CorridorScanComplexItem::canonicalName || complexItemType == CorridorScanComplexItem::jsonComplexItemTypeValue) {
        return new CorridorScanComplexItem(masterController, flyView, kmlOrShpFile);
    }
    if (complexItemType == StructureScanComplexItem::canonicalName || complexItemType == StructureScanComplexItem::jsonComplexItemTypeValue) {
        return new StructureScanComplexItem(masterController, flyView, kmlOrShpFile);
    }
    if (complexItemType == FixedWingLandingComplexItem::canonicalName || complexItemType == FixedWingLandingComplexItem::jsonComplexItemTypeValue) {
        return new FixedWingLandingComplexItem(masterController, flyView);
    }
    if (complexItemType == VTOLLandingComplexItem::canonicalName || complexItemType == VTOLLandingComplexItem::jsonComplexItemTypeValue) {
        return new VTOLLandingComplexItem(masterController, flyView);
    }
    return nullptr;
}

}  // namespace MissionPlanningDefaults
