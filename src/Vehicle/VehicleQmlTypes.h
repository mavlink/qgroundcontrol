#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "Autotune.h"
#include "FTPController.h"
#include "MAVLinkLogManager.h"
#include "MAVLinkSigningKeys.h"
#include "MultiVehicleManager.h"
#include "RemoteIDManager.h"
#include "TrajectoryPoints.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "VehicleObjectAvoidance.h"
#include "VehicleReadiness.h"
#include "VehicleSigningController.h"
#include "VehicleSupports.h"

struct AutotuneQmlType
{
    Q_GADGET
    QML_FOREIGN(Autotune)
    QML_NAMED_ELEMENT(Autotune)
    QML_UNCREATABLE("")
};

struct FTPControllerQmlType
{
    Q_GADGET
    QML_FOREIGN(FTPController)
    QML_NAMED_ELEMENT(FTPController)
};

struct MAVLinkLogManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(MAVLinkLogManager)
    QML_NAMED_ELEMENT(MAVLinkLogManager)
    QML_UNCREATABLE("")
};

struct MAVLinkSigningKeyQmlType
{
    Q_GADGET
    QML_FOREIGN(MAVLinkSigningKey)
    QML_NAMED_ELEMENT(MAVLinkSigningKey)
    QML_UNCREATABLE("")
};

struct MAVLinkSigningKeysQmlType
{
    Q_GADGET
    QML_FOREIGN(MAVLinkSigningKeys)
    QML_ANONYMOUS
};

struct MultiVehicleManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(MultiVehicleManager)
    QML_NAMED_ELEMENT(MultiVehicleManager)
    QML_UNCREATABLE("")
};

struct RemoteIDManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(RemoteIDManager)
    QML_NAMED_ELEMENT(RemoteIDManager)
    QML_UNCREATABLE("")
};

struct TrajectoryPointsQmlType
{
    Q_GADGET
    QML_FOREIGN(TrajectoryPoints)
    QML_NAMED_ELEMENT(TrajectoryPoints)
    QML_UNCREATABLE("")
};

struct VehicleQmlType
{
    Q_GADGET
    QML_FOREIGN(Vehicle)
    QML_NAMED_ELEMENT(Vehicle)
    QML_UNCREATABLE("")
};

struct VehicleLinkManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleLinkManager)
    QML_NAMED_ELEMENT(VehicleLinkManager)
    QML_UNCREATABLE("")
};

struct VehicleObjectAvoidanceQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleObjectAvoidance)
    QML_NAMED_ELEMENT(VehicleObjectAvoidance)
    QML_UNCREATABLE("")
};

struct VehicleReadinessQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleReadiness)
    QML_NAMED_ELEMENT(VehicleReadiness)
    QML_UNCREATABLE("")
};

struct VehicleSigningControllerQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleSigningController)
    QML_NAMED_ELEMENT(VehicleSigningController)
    QML_UNCREATABLE("")
};

struct VehicleSupportsQmlType
{
    Q_GADGET
    QML_FOREIGN(VehicleSupports)
    QML_NAMED_ELEMENT(VehicleSupports)
    QML_UNCREATABLE("")
};
