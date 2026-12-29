#include "GPSManager.h"

#include <optional>
#include <utility>

#include <QtCore/QApplicationStatic>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>

#include "GPSCorrectionManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverBluetooth.h"
#include "GPSReceiverFactGroup.h"
#include "GPSSettingsBindings.h"
#include "LinkManager.h"
#include "NTRIPGgaReporter.h"
#include "NTRIPManager.h"
#include "NTRIPVehicleGgaSource.h"
#include "PositionManager.h"
#include "PositionReceiverSettings.h"
#include "QGCCorePlugin.h"
#include "QGCLoggingCategory.h"
#include "QGCNetworkAvailabilityMonitor.h"
#include "RTKSettings.h"
#include "RuntimeScheduler.h"
#include "SettingsManager.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialPortManager.h"
#endif

QGC_LOGGING_CATEGORY(GPSManagerLog, "GPS.GPSManager")

Q_APPLICATION_STATIC(GPSManager, _gpsManager);

namespace {

GPSReceiver::Dependencies receiverDependencies(GPSReceiver::Dependencies dependencies, SerialPortManager* serialPorts)
{
#ifndef QGC_NO_SERIAL_LINK
    dependencies.serialPorts = serialPorts ? serialPorts : SerialPortManager::instance();
#else
    Q_UNUSED(serialPorts)
#endif
    return dependencies;
}

}  // namespace

GPSManager::GPSManager(QObject* parent, RuntimeScheduler* scheduler, SerialPortManager* serialPorts)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, nullptr))
    , _corrections(new GPSCorrectionManager(this, _scheduler))
    , _positionManager(new PositionManager(this, _scheduler))
    , _bluetooth(new GPSReceiverBluetooth(this))
    , _positionReceiver(new GPSReceiver(
          this, _scheduler, receiverDependencies({.corrections = _corrections, .positions = _positionManager, .positionOnly = true, .bluetooth = _bluetooth}, serialPorts)))
    , _receiver(new GPSReceiver(this, _scheduler, receiverDependencies({.corrections = _corrections, .positions = _positionManager, .bluetooth = _bluetooth}, serialPorts)))
    , _ntripManager(new NTRIPManager(this, _scheduler, {.corrections = _corrections, .network = new QGCNetworkAvailabilityMonitor(this)}))
    , _vehicleGga(new NTRIPVehicleGgaSource(_scheduler, this))
{
    qCDebug(GPSManagerLog) << this;
    _receiver->setOtherReceiver(_positionReceiver);
    _positionReceiver->setOtherReceiver(_receiver);
    connect(_receiver, &GPSReceiver::receiverChanged, this, &GPSManager::_updateBaseStart);
    connect(_receiver, &GPSReceiver::errorMessageChanged, this, &GPSManager::_updateBaseStart);
    connect(_receiver, &GPSReceiver::configurationChanged, this, &GPSManager::_updateBaseStart);
    connect(_receiver->facts(), &FactGroup::telemetryAvailableChanged, this, &GPSManager::_updateBaseStart);
    for (GPSReceiver* const receiver : {_receiver, _positionReceiver}) {
        connect(receiver, &GPSReceiver::receiverChanged, this, &GPSManager::_updateNtripReceiver);
    }
    _positionManager->setPlatformSourceFactory([](QObject* sourceParent) { return QGCCorePlugin::instance()->createPositionSource(sourceParent); });
    if (!scheduler) {
        // The last child, so the services it runs are destroyed before it.
        _scheduler->setParent(this);
    }
}

GPSManager::~GPSManager()
{
    shutdown();
    qCDebug(GPSManagerLog) << this;
}

GPSManager* GPSManager::instance()
{
    return _gpsManager();
}

bool GPSManager::saveCurrentBasePosition(const QString& siteName)
{
    auto* const facts = _receiver->facts();
    const auto base = facts->currentBasePosition();
    if (!base || _savingBasePosition) {
        return false;
    }
    const QScopedValueRollback saving(_savingBasePosition, true);
    // A settings observer can restart the survey and get the same coordinates and accuracy again.
    const quint64 revision = facts->_basePositionRevision;
    RTKSettings* settings = SettingsManager::instance()->rtkSettings();
    const bool saved = settings->setFixedBasePosition(
        {.name = siteName,
         .latitude = base->position.latitudeDegrees,
         .longitude = base->position.longitudeDegrees,
         .altitude = base->position.altitudeMeters,
         .accuracy = base->accuracyMeters});
    facts->_setBasePositionSaveResult(revision, saved);
    return saved;
}

bool GPSManager::startBaseAtSite(const QString& siteName)
{
    RTKSettings* const settings = SettingsManager::instance()->rtkSettings();
    if (_receiver->effectiveConnectionType() == RTKSettings::Udp || !settings->useBaseSite(siteName)) {
        return false;
    }
    const bool passive = settings->receiverRole()->rawValue().toInt() == RTKSettings::Passive;
    settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    settings->receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    _receiver->restart();
    _startingBase = _startingBase || passive;
    _updateBaseStart();
    return true;
}

void GPSManager::returnToPassive()
{
    SettingsManager::instance()->rtkSettings()->receiverRole()->setRawValue(RTKSettings::Passive);
    _receiver->restart();
}

void GPSManager::_updateBaseStart()
{
    if (_receiver->facts()->telemetryAvailable() || _receiver->configuration().receiverRole != RTKSettings::ConfiguredBase) {
        _startingBase = false;
    }
    const bool failed = _startingBase && !_receiver->hasReceiver() && !_receiver->errorMessage().isEmpty();
    if (std::exchange(_baseStartFailed, failed) != failed) {
        emit baseStartFailedChanged();
    }
}

void GPSManager::_updateNtripReceiver()
{
    _ntripManager->setReceiverConnected(_receiver->takesCorrections() || _positionReceiver->takesCorrections());
}

void GPSManager::init()
{
    if (_initialized || _shutdown) {
        return;
    }
    _initialized = true;
    SettingsManager* const settings = SettingsManager::instance();
    GPSSettingsBindings::bindPosition(settings->rtkSettings(), settings->positionReceiverSettings(), _positionManager);
    _positionManager->init();
    _initGgaSources();
    GPSSettingsBindings::bindReceiver(settings->rtkSettings(), _receiver);
    GPSSettingsBindings::bindPositionReceiver(settings->positionReceiverSettings(), _positionReceiver);
    GPSSettingsBindings::bindCorrections(settings->gpsCorrectionSettings(), _corrections);
    GPSSettingsBindings::bindNtrip(settings->ntripSettings(), _ntripManager);
    _ntripManager->init();
    const auto suspended = [] { return LinkManager::instance()->connectionsSuspended(); };
    _receiver->startConnectionPolling(suspended);
    _positionReceiver->startConnectionPolling(suspended);
}

void GPSManager::shutdown()
{
    if (_shutdown) {
        return;
    }
    _shutdown = true;
    qCDebug(GPSManagerLog) << "Shutting down GPS sources and correction outputs";
    _receiver->shutdown();
    _positionReceiver->shutdown();
    _ntripManager->shutdown();
    _corrections->shutdown();
    _positionManager->shutdown();
}

void GPSManager::_initGgaSources()
{
    using Source = NTRIPGgaReporter::PositionSource;
    using Observation = std::optional<GPSObservation>;
    _vehicleGga->attach(_ntripManager);
    _ntripManager->setGgaPositionProvider(Source::RTKReceiver, [receiver = QPointer<GPSReceiver>(_receiver)]() -> Observation {
        return receiver ? receiver->acceptedPositionObservation(GPSObservation::PositionUse::Gga) : std::nullopt;
    });
    _ntripManager->setGgaPositionProvider(Source::GCSPosition, [positionManager = QPointer<PositionManager>(_positionManager)]() -> Observation {
        return positionManager ? positionManager->acceptedObservation(GPSObservation::PositionUse::Gga) : std::nullopt;
    });
}
