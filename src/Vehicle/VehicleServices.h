#pragma once

#include <QtCore/QVariantList>

#include "InitialConnectStateMachine.h"

class GimbalController;
class QGCCameraManager;
class Vehicle;

/// Installed by the application before creating connected or offline vehicles.
struct VehicleServices
{
    InitialConnectStateMachine::PlanRequests (*bindPlans)(Vehicle&, bool startsInitialConnect) = nullptr;
    void (*sendPlan)(Vehicle*, const QString&) = nullptr;
    GimbalController* (*createGimbalController)(Vehicle*) = nullptr;
    const QVariantList& (*cameraList)(const QGCCameraManager*) = nullptr;
    void (*stopCameraTracking)(QGCCameraManager*) = nullptr;
    bool (*activeJoystickEnabled)() = nullptr;
};
