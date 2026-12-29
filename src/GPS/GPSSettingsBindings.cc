#include "GPSSettingsBindings.h"

#include <chrono>

#include <QtCore/QSet>

#include "Fact.h"
#include "GPSCorrectionSettings.h"
#include "NTRIPSettings.h"
#include "PositionManager.h"
#include "PositionReceiverSettings.h"
#include "QGCLoggingCategory.h"
#include "RTKSettings.h"

QGC_LOGGING_CATEGORY(GPSSettingsBindingsLog, "GPS.GPSSettingsBindings")

namespace {

using CorrectionsConfig = GPSCorrectionManager::Configuration;
using NTRIPConfig = NTRIPManager::Configuration;
using ReceiverConfig = GPSReceiver::Configuration;
using PositionConfig = PositionManager::Configuration;

/// Reads setting values and records the Facts read, which the binding then watches.
class FactReader
{
public:
    QVariant operator()(Fact* fact)
    {
        _facts.append(fact);
        return fact->rawValue();
    }

    const QList<Fact*>& facts() const { return _facts; }

private:
    QList<Fact*> _facts;
};

CorrectionsConfig correctionsFromSettings(GPSCorrectionSettings* settings, FactReader& read)
{
    CorrectionsConfig configuration;
    const int source = read(settings->correctionSource()).toInt();
    if (source >= GPSCorrectionSettings::HighestPriority && source < GPS_CORRECTION_SOURCE_COUNT) {
        configuration.source = static_cast<GPSCorrectionSettings::CorrectionSource>(source);
    } else {
        qCWarning(GPSSettingsBindingsLog) << "Invalid correction source; using automatic selection";
    }
    if (read(settings->correctionVehicles()).toInt() == GPSCorrectionSettings::ActiveVehicle) {
        configuration.vehicles = GPSCorrectionSettings::ActiveVehicle;
    }
    configuration.udpInput.enabled = read(settings->rtcmUdpInputEnabled()).toBool();
    configuration.udpInput.port = read(settings->rtcmUdpInputPort()).value<quint16>();
    configuration.udpOutput.enabled = read(settings->rtcmUdpOutputEnabled()).toBool();
    configuration.udpOutput.address = read(settings->rtcmUdpOutputAddress()).toString().trimmed();
    configuration.udpOutput.port = read(settings->rtcmUdpOutputPort()).value<quint16>();
    configuration.caster.enabled = read(settings->rtcmCasterEnabled()).toBool();
    configuration.caster.port = read(settings->rtcmCasterPort()).value<quint16>();
    configuration.caster.password = read(settings->rtcmCasterPassword()).toString();
    return configuration;
}

NTRIPConfig ntripFromSettings(NTRIPSettings* settings, FactReader& read)
{
    NTRIPConfig configuration;
    configuration.enabled = read(settings->ntripServerConnectEnabled()).toBool();
    configuration.connection = settings->readCaster({}, read).connection();
    configuration.filter.whitelist = read(settings->ntripWhitelist()).toString();
    configuration.gga.source = static_cast<NTRIPGgaReporter::PositionSource>(read(settings->ntripGgaPositionSource()).toInt());
    configuration.gga.interval = std::chrono::seconds(read(settings->ntripGgaIntervalSec()).toUInt());
    configuration.requireVehicle = read(settings->ntripRequireVehicle()).toBool();
    configuration.failover = read(settings->ntripFailoverEnabled()).toBool();
    // Read to be watched: the settings have parsed the stored list by the time a change reaches this binding.
    (void) read(settings->ntripSavedCasters());
    const auto savedCasters = settings->savedCasters();
    for (const NTRIPSavedCaster& saved : savedCasters) {
        configuration.savedCasters.append({saved.name, saved.connection()});
    }
    return configuration;
}

/// Every base setting is read, whichever mode is selected, so each is watched.
GPSBaseStationConfig baseStationFromSettings(RTKSettings* settings, FactReader& read)
{
    using Mode = BaseModeDefinition::Mode;
    const auto mode = static_cast<Mode>(read(settings->useFixedBasePosition()).toInt());
    const auto site = settings->readFixedBasePosition(read);
    const GPSBaseStationConfig::SurveyIn surveyIn{
        .accuracyMeters = read(settings->surveyInAccuracyLimit()).toDouble(), .duration = std::chrono::seconds(read(settings->surveyInMinObservationDuration()).value<int64_t>())};
    const GPSBaseStationConfig::ReceiverAveraging averaging{.maximumDuration = std::chrono::seconds(read(settings->receiverAveragingDuration()).value<uint32_t>())};

    const auto constellations = GPSCorrectionConstellations::fromInt(read(settings->baseCorrectionConstellations()).toInt());
    GPSBaseStationConfig base{
        .compactObservations = read(settings->compactRtcmCorrections()).toBool(), .correctionConstellations = constellations & GPS_ALL_CORRECTION_CONSTELLATIONS};
    switch (mode) {
    case Mode::BaseFixed:
        base.mode = GPSBaseStationConfig::Fixed{.position = {site.latitude, site.longitude, site.antennaAltitude()}, .accuracyMeters = static_cast<float>(site.accuracy)};
        break;
    case Mode::BaseReceiverAveraging:
        base.mode = averaging;
        break;
    case Mode::BaseSurveyIn:
        base.mode = surveyIn;
        break;
    default:
        qCWarning(GPSSettingsBindingsLog) << "Invalid base mode; using survey-in";
        base.mode = surveyIn;
        break;
    }
    return base;
}

template <typename Settings>
void readConnection(ReceiverConfig& configuration, Settings* settings, FactReader& read)
{
    configuration.connectionType = static_cast<RTKSettings::ConnectionType>(read(settings->connectionType()).toInt());
    configuration.tcpHost = read(settings->tcpHost()).toString();
    configuration.tcpPort = read(settings->tcpPort()).toUInt();
    configuration.udpPort = read(settings->udpPort()).toUInt();
    configuration.bluetoothAddress = read(settings->bluetoothAddress()).toString().trimmed().toUpper();
    configuration.bluetoothName = read(settings->bluetoothName()).toString();
    configuration.serialDevice = read(settings->serialDevice()).toString();
    configuration.serialBaudRate = read(settings->serialBaudRate()).toUInt();
    configuration.sendCorrections = read(settings->sendCorrections()).toBool();
}

ReceiverConfig receiverFromSettings(RTKSettings* settings, FactReader& read)
{
    ReceiverConfig configuration;
    configuration.receiverRole = static_cast<RTKSettings::ReceiverRole>(read(settings->receiverRole()).toInt());
    configuration.forwardReceiverRtcm = read(settings->forwardReceiverRtcm()).toBool();
    configuration.baseReceiverManufacturer = read(settings->baseReceiverManufacturers()).toInt();
    readConnection(configuration, settings, read);
    configuration.base = baseStationFromSettings(settings, read);
    configuration.autoConnect = read(settings->autoConnect()).toBool();
    return configuration;
}

ReceiverConfig positionReceiverFromSettings(PositionReceiverSettings* settings, FactReader& read)
{
    ReceiverConfig configuration;
    configuration.receiverRole = RTKSettings::Passive;
    configuration.forwardReceiverRtcm = false;
    readConnection(configuration, settings, read);
    configuration.autoConnect = read(settings->enabled()).toBool();
    return configuration;
}

PositionConfig positionSourceFromSettings(RTKSettings* settings, FactReader& read)
{
    return {
        .sourceMode = static_cast<PositionManager::SourceMode>(read(settings->gcsPositionSource()).toInt()), .headingOffsetDegrees = read(settings->gcsHeadingOffset()).toDouble()};
}

/// The groups the ground station position is configured in.
struct PositionSettings
{
    RTKSettings* source = nullptr;
    PositionReceiverSettings* positionReceiver = nullptr;
};

/// A position receiver in use is the receiver source, connected or not.
PositionConfig positionFromSettings(PositionSettings settings, FactReader& read)
{
    PositionConfig configuration = positionSourceFromSettings(settings.source, read);
    configuration.receiver = read(settings.positionReceiver->enabled()).toBool() ? PositionManager::Receiver::Position : PositionManager::Receiver::Rtk;
    return configuration;
}

/// The log names whether these are set, never their values: credentials and the base station's location.
bool redacted(const Fact* fact)
{
    static const QSet<QString> names{
        QString::fromLatin1(NTRIPSettings::ntripSavedCastersName),          QString::fromLatin1(NTRIPSettings::ntripPasswordName),
        QString::fromLatin1(RTKSettings::fixedBasePositionLatitudeName),    QString::fromLatin1(RTKSettings::fixedBasePositionLongitudeName),
        QString::fromLatin1(RTKSettings::fixedBasePositionAltitudeName),    QString::fromLatin1(RTKSettings::fixedBaseAntennaHeightName),
        QString::fromLatin1(GPSCorrectionSettings::rtcmCasterPasswordName),
    };
    return names.contains(fact->name());
}

void logSetting(const Fact* fact)
{
    const QString value = fact->rawValue().toString();
    const QString shown = !redacted(fact) ? value : (value.isEmpty() ? QStringLiteral("<empty>") : QStringLiteral("<set>"));
    qCDebug(GPSSettingsBindingsLog).noquote() << fact->name() << "=" << shown;
}

/// @a settings is a settings group, or the groups a configuration is built from.
template <typename Settings, typename Configuration>
QList<Fact*> readFacts(Settings settings, Configuration (*build)(Settings, FactReader&))
{
    FactReader reader;
    (void) build(settings, reader);
    return reader.facts();
}

/// Applies the built configuration to @a target now and whenever a Fact it reads changes, logging each value.
template <typename Settings, typename Configuration, typename Target>
void bind(Settings settings, Configuration (*build)(Settings, FactReader&), Target* target, void (Target::*setter)(const Configuration&))
{
    const auto apply = [settings, build, target, setter]() {
        FactReader reader;
        (target->*setter)(build(settings, reader));
        return reader.facts();
    };
    for (Fact* const fact : apply()) {
        logSetting(fact);
        QObject::connect(fact, &Fact::rawValueChanged, target, [apply, fact]() {
            logSetting(fact);
            (void) apply();
        });
    }
}

void bindSerialDevice(GPSReceiver* receiver, Fact* serialDevice)
{
    // The receiver accepts a new name for its current port without reconnecting.
    QObject::connect(receiver, &GPSReceiver::serialDeviceRenamed, serialDevice, [serialDevice](const QString& device) { serialDevice->setRawValue(device); });
}

}  // namespace

QList<Fact*> GPSSettingsBindings::_boundFacts(GPSCorrectionSettings* settings)
{
    return readFacts(settings, correctionsFromSettings);
}

QList<Fact*> GPSSettingsBindings::_boundFacts(NTRIPSettings* settings)
{
    return readFacts(settings, ntripFromSettings);
}

QList<Fact*> GPSSettingsBindings::_boundFacts(PositionReceiverSettings* settings)
{
    return readFacts(settings, positionReceiverFromSettings);
}

QList<Fact*> GPSSettingsBindings::_boundFacts(RTKSettings* settings)
{
    return readFacts(settings, receiverFromSettings) + readFacts(settings, positionSourceFromSettings);
}

void GPSSettingsBindings::bindCorrections(GPSCorrectionSettings* settings, GPSCorrectionManager* corrections)
{
    if (!settings || !corrections) {
        return;
    }
    bind(settings, correctionsFromSettings, corrections, &GPSCorrectionManager::setConfiguration);
}

void GPSSettingsBindings::bindNtrip(NTRIPSettings* settings, NTRIPManager* ntrip)
{
    if (!settings || !ntrip) {
        return;
    }
    // Let retry finish before a change to the enable Fact can reconfigure the manager.
    QObject::connect(
        ntrip, &NTRIPManager::enableRequested, ntrip,
        [settings, ntrip]() {
            if (ntrip->configuration().enabled) {
                settings->ntripServerConnectEnabled()->setRawValue(true);
            }
        },
        Qt::QueuedConnection);
    // The manager has already applied the pin. Store it before another Fact can replay the old value.
    QObject::connect(ntrip, &NTRIPManager::certificatePinChanged, ntrip, [settings, ntrip](const QString& pin) {
        if (pin == ntrip->configuration().connection.pinnedCertificate) {
            settings->ntripPinnedCertificate()->setRawValue(pin);
        }
    });
    bind(settings, ntripFromSettings, ntrip, &NTRIPManager::setConfiguration);
}

void GPSSettingsBindings::bindReceiver(RTKSettings* settings, GPSReceiver* receiver)
{
    if (!settings || !receiver) {
        return;
    }
    bindSerialDevice(receiver, settings->serialDevice());
    bind(settings, receiverFromSettings, receiver, &GPSReceiver::setConfiguration);
}

void GPSSettingsBindings::bindPositionReceiver(PositionReceiverSettings* settings, GPSReceiver* receiver)
{
    if (!settings || !receiver) {
        return;
    }
    bindSerialDevice(receiver, settings->serialDevice());
    bind(settings, positionReceiverFromSettings, receiver, &GPSReceiver::setConfiguration);
    // Disabling the dedicated receiver also closes a manually opened connection.
    QObject::connect(settings->enabled(), &Fact::rawValueChanged, receiver, [receiver](const QVariant& enabled) {
        if (!enabled.toBool()) {
            receiver->disconnectReceiver();
        }
    });
}

void GPSSettingsBindings::bindPosition(RTKSettings* settings, PositionReceiverSettings* positionReceiver, PositionManager* positions)
{
    if (!settings || !positionReceiver || !positions) {
        return;
    }
    bind(PositionSettings{settings, positionReceiver}, positionFromSettings, positions, &PositionManager::setConfiguration);
}
