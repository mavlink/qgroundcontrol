#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "AutoPilotPlugin.h"
#include "VehicleComponent.h"
#include "VehicleSummaryItem.h"

struct AutoPilotPluginQmlType
{
    Q_GADGET
    QML_FOREIGN(AutoPilotPlugin)
    QML_NAMED_ELEMENT(AutoPilotPlugin)
    QML_UNCREATABLE("")
};

struct VehicleComponentQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleComponent)
    QML_NAMED_ELEMENT(VehicleComponent)
    QML_UNCREATABLE("")
};

struct VehicleSummaryItemQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleSummaryItem)
    QML_VALUE_TYPE(vehicleSummaryItem)
};

namespace VehicleSummaryStateForeign {

Q_NAMESPACE
QML_NAMED_ELEMENT(VehicleSummaryState)
QML_FOREIGN_NAMESPACE(VehicleSummaryState)

}  // namespace VehicleSummaryStateForeign
