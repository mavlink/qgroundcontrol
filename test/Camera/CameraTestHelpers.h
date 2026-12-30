#pragma once

#include <QtTest/QTest>

#include "MavlinkCameraControlInterface.h"
#include "QGCCameraManager.h"
#include "QGCMAVLink.h"
#include "QmlObjectListModel.h"
#include "UnitTestBase.h"
#include "Vehicle.h"

namespace CameraTest {

/// Makes one of the vehicle's cameras the current one, which without this is whichever announced itself first
/// @return The selected camera, or null if it did not appear or could not be selected
inline MavlinkCameraControlInterface* selectCamera(Vehicle* vehicle, int compId = MAV_COMP_ID_CAMERA)
{
    QGCCameraManager* const cameraManager = vehicle ? vehicle->cameraManager() : nullptr;
    if (!cameraManager) {
        return nullptr;
    }
    MavlinkCameraControlInterface* camera = nullptr;
    (void) UnitTestBase::waitForCondition(
        [&] {
            for (int i = 0; i < cameraManager->cameras()->count(); i++) {
                auto* const candidate = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
                if (candidate && (candidate->compID() == compId)) {
                    camera = candidate;
                    cameraManager->setCurrentCamera(i);
                    return true;
                }
            }
            return false;
        },
        TestTimeout::longMs(), u"camera announced");
    return cameraManager->currentCameraInstance() == camera ? camera : nullptr;
}

}  // namespace CameraTest
