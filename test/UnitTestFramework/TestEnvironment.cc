#include "TestEnvironment.h"

#include <chrono>

#ifdef Q_OS_DARWIN
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#endif

#include "AppSettings.h"
#include "AudioOutput.h"
#include "FirmwarePlugin.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "SigningChannel.h"
#include "TransectStyleComplexItem.h"
#include "VideoBackendInit.h"

#ifndef QGC_NO_SERIAL_LINK
#include "FirmwareUpgradeController.h"
#endif

namespace TestEnvironment {

#ifdef Q_OS_DARWIN
bool hasMetalDevice()
{
    QRhiMetalInitParams params;
    return QRhi::probe(QRhi::Metal, &params);
}
#endif

void apply()
{
    using std::chrono::milliseconds;

#ifdef Q_OS_MACOS
    if (!hasMetalDevice()) {
        // Offscreen Qt Quick uses software, but multimedia also creates its own RHI.
        if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
            (void) qputenv("QSG_RHI_BACKEND", "null");
        }
#ifdef QGC_GST_STREAMING
        // On these VMs VideoToolbox advertises decoders that fail once decoding starts.
        if (!qEnvironmentVariableIsSet("GST_PLUGIN_FEATURE_RANK")) {
            (void) qputenv("GST_PLUGIN_FEATURE_RANK", "vtdec:0,vtdec_hw:0");
        }
#endif
    }
#endif

    ParameterManager::timings = {.hashCheck = milliseconds(200), .paramRequestList = milliseconds(500), .waitingParam = milliseconds(500)};
    // The ack timeout stays the application's: MavCommandAckTimeoutFixture changes it for the tests that wait for one
    MavCommandQueue::timings.responseCheckInterval = milliseconds(50);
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
    VideoBackendInit::setBackendInitEnabled(false);
}

}  // namespace TestEnvironment
