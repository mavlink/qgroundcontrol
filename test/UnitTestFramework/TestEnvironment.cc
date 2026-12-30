#include "TestEnvironment.h"

#include <chrono>

#include "FTPManager.h"
#include "GimbalController.h"
#include "MavCommandQueue.h"
#include "ParameterManager.h"
#include "PlanManager.h"
#include "SigningChannel.h"
#include "TransectStyleComplexItem.h"
#include "VehicleCameraControl.h"

namespace TestEnvironment {

void apply()
{
    using std::chrono::milliseconds;

    ParameterManager::timings = {.hashCheck = milliseconds(200), .paramRequestList = milliseconds(500), .waitingParam = milliseconds(500)};
    PlanManager::timings = {.ackTimeout = milliseconds(50), .retryTimeout = milliseconds(10)};
    // Allows for queued MockLink replies during UI startup
    FTPManager::ackTimeout = milliseconds(100);
    // The ack timeout stays the application's: MavCommandAckTimeoutFixture changes it for the tests that wait for one
    MavCommandQueue::timings.responseCheckInterval = milliseconds(50);
    GimbalController::timings = {.rateResend = milliseconds(50), .statusRequestSpacing = milliseconds(50)};
    VehicleCameraControl::timings = {.settingsRefresh = milliseconds(50), .continuousZoomRefresh = milliseconds(50)};
    SigningChannel::detectCooldown = milliseconds(200);
    TransectStyleComplexItem::terrainQueryDelay = milliseconds(10);
}

}  // namespace TestEnvironment
