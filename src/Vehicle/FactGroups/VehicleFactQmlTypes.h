#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "BatteryFactGroupListModel.h"
#include "EscStatusFactGroupListModel.h"
#include "FactGroupListModel.h"
#include "VehicleGPSFactGroup.h"

struct BatteryFactGroupListModelQmlType
{
    Q_GADGET
    QML_FOREIGN(BatteryFactGroupListModel)
    QML_NAMED_ELEMENT(BatteryFactGroupListModel)
    QML_UNCREATABLE("")
};

struct EscStatusFactGroupListModelQmlType
{
    Q_GADGET
    QML_FOREIGN(EscStatusFactGroupListModel)
    QML_NAMED_ELEMENT(EscStatusFactGroupListModel)
    QML_UNCREATABLE("")
};

struct FactGroupListModelQmlType
{
    Q_GADGET
    QML_FOREIGN(FactGroupListModel)
    QML_NAMED_ELEMENT(FactGroupListModel)
    QML_UNCREATABLE("")
};

struct VehicleGPSFactGroupQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleGPSFactGroup)
    QML_NAMED_ELEMENT(VehicleGPSFactGroup)
    QML_UNCREATABLE("")
};
