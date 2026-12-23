#pragma once

#include <optional>

#include <QtCore/QVariant>

#include "Fact.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"

/// Saved receiver settings and the application's scripted receiver, shared by the GPS panel and indicator suites.
namespace GPSTest {

/// Sets the application's receiver settings for a manufacturer.
struct RTKSettingsFixture
{
    RTKSettings* settings = SettingsManager::instance()->rtkSettings();
    Fact* autoConnect = settings->autoConnect();

    explicit RTKSettingsFixture(int manufacturer)
    {
        const bool passive = manufacturer == gpsReceiverManufacturerForType(GPSType::passive);
        autoConnect->setRawValue(false);
        settings->receiverRole()->setRawValue(passive ? RTKSettings::Passive : RTKSettings::ConfiguredBase);
        settings->forwardReceiverRtcm()->setRawValue(true);
        if (!passive) {
            settings->baseReceiverManufacturers()->setRawValue(manufacturer);
        }
        settings->useFixedBasePosition()->setRawValue(0);
        settings->serialDevice()->setRawValue(QStringLiteral("/test/receiver"));
        settings->serialBaudRate()->setRawValue(115200);
        settings->savedBaseSites()->setRawValue(QString());
        settings->fixedBasePositionLatitude()->setRawValue(0);
        settings->fixedBasePositionLongitude()->setRawValue(0);
        settings->fixedBasePositionAltitude()->setRawValue(0);
        settings->fixedBasePositionFormat()->setRawValue(0);
        settings->fixedBaseAntennaHeight()->setRawValue(0);
        settings->fixedBasePositionAccuracy()->setRawValue(0);
        settings->baseCorrectionConstellations()->setRawValue(GPS_ALL_CORRECTION_CONSTELLATIONS.toInt());
        settings->compactRtcmCorrections()->setRawValue(false);
        settings->connectionType()->setRawValue(RTKSettings::Serial);
        // Builds without serial links connect the saved serial selection over TCP.
        settings->tcpHost()->setRawValue(QStringLiteral("127.0.0.1"));
        settings->tcpPort()->setRawValue(2102);
    }
};

/// The application's receiver as a scripted u-blox base over TCP, with normal Fact notification timing.
class AppReceiver
{
public:
    AppReceiver() { _receiver->setWorkerFactory(_workers.workerFactory()); }

    ~AppReceiver()
    {
        _receiver->disconnectReceiver();
        _workers.finishRetired();
        _receiver->setWorkerFactory({});
        _receiver->setConfiguration(_unbound);
    }

    AppReceiver(const AppReceiver&) = delete;
    AppReceiver& operator=(const AppReceiver&) = delete;

    GPSReceiverFactGroup* facts() const { return _receiver->facts(); }

    /// Connects the receiver as a survey-in base, which reports ready.
    [[nodiscard]] bool connect()
    {
        if (!connectOverTcp(*_receiver)) {
            return false;
        }
        _workers.current()->ready();
        return true;
    }

    void disconnect() { _receiver->disconnectReceiver(); }

    void satellites(const GPSSatelliteReport& report) { _workers.current()->satellites(report); }

    /// Reports a valid survey with the given accuracy, if known.
    void survey(std::optional<double> accuracy, bool active = false, GPSEllipsoidPosition position = kSurveyedPosition)
    {
        _workers.current()->survey({.position = position, .meanAccuracyMeters = accuracy, .valid = true, .active = active});
    }

private:
    GPSReceiver* const _receiver = GPSManager::instance()->receiver();
    const GPSReceiver::Configuration _unbound = _receiver->configuration();
    ScriptedReceiverWorkerFactory _workers;
};

}  // namespace GPSTest
