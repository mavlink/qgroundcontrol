#include "TestEnvironment.h"

#include <chrono>

#include "AppSettings.h"
#include "AudioOutput.h"
#include "FTPManager.h"
#include "FirmwarePlugin.h"
#include "GimbalController.h"
#include "MapSuppliers.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "PlanManager.h"
#include "SigningChannel.h"
#include "TransectStyleComplexItem.h"
#include "VehicleCameraControl.h"
#include "VideoBackendInit.h"

#ifndef QGC_NO_SERIAL_LINK
#include "FirmwareUpgradeController.h"
#endif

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

    // RC tests send their own RC channels
    MockLink::behavior = {.sendRcChannels = false, .homePositionDelay = 0, .gpsPositionDelay = 0, .paramsPerBatch = 25};

    AppSettings::defaultSaveLocation = QStandardPaths::TempLocation;
    // Loading the platform's speech plugins can log critical errors, which fail the run
    AudioOutput::setEngineName(QStringLiteral("none"));
    FirmwarePlugin::setVersionCheckEnabled(false);
#ifndef QGC_NO_SERIAL_LINK
    FirmwareUpgradeController::setCatalogDownloadsEnabled(false);
#endif
    MapSuppliers::setListDownloadsEnabled(false);
    VideoBackendInit::setBackendInitEnabled(false);
}

}  // namespace TestEnvironment
