#include "GPSReceiverSession.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

#include <QtPositioning/QGeoCoordinate>

#include "GPSCorrectionManager.h"
#include "GPSCorrectionSelector.h"
#include "GPSProtocolMath.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverDiagnostics.h"
#include "Geodesy.h"
#include "MonotonicClock.h"
#include "PositionManager.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(GPSReceiverSessionLog, "GPS.Receiver.GPSReceiverSession")

namespace {

/// The separation the receiver reports near @a base. Without a fix a receiver can report heights for another place.
std::optional<double> geoidSeparationAt(const GPSEllipsoidPosition& base, const GPSNavigationValues& navigation)
{
    constexpr double MAXIMUM_DISTANCE_METERS = 1000;
    const QGeoCoordinate reported(navigation.latitudeDegrees, navigation.longitudeDegrees);
    const double separation = navigation.altitudeEllipsoidMeters - navigation.altitudeMslMeters;
    if (!reported.isValid() || !std::isfinite(separation) || Geodesy::geodesicDistance({base.latitudeDegrees, base.longitudeDegrees}, reported) > MAXIMUM_DISTANCE_METERS) {
        return std::nullopt;
    }
    return separation;
}

}  // namespace

void GPSBaseStationState::applySurvey(const GPSSurveyReport& report)
{
    if (!mode) {
        return;
    }
    if (*mode == BaseModeDefinition::Mode::BaseFixed) {
        if (report.fixedCheck) {
            fixedCheck = report.fixedCheck;
        }
        return;
    }
    const bool located = std::isfinite(report.position.latitudeDegrees) && std::isfinite(report.position.longitudeDegrees);
    const double accuracy = report.meanAccuracyMeters.value_or(surveyAccuracyLimitMeters.value_or(std::numeric_limits<double>::quiet_NaN()));
    if (report.isComplete() && located && std::isfinite(accuracy)) {
        position = std::pair(report.position, accuracy);
    } else {
        position.reset();
    }
}

GPSReceiverConfig gpsReceiverConfigFor(const GPSBaseStationConfig& base, GPSType type, uint32_t baudRate, bool allowPersistentChanges, QString* error)
{
    GPSReceiverConfig config{.baudRate = baudRate, .allowPersistentChanges = allowPersistentChanges};
    if (type != GPSType::passive) {
        config.base = base;
        // The option is hidden for receivers that cannot send MSM4, so it never blocks their connection.
        const auto capabilities = gpsReceiverCapabilities(type);
        config.base.compactObservations = base.compactObservations && capabilities.compactObservations;
        if (!capabilities.correctionConstellations) {
            config.base.correctionConstellations = GPS_ALL_CORRECTION_CONSTELLATIONS;
        }
    }
    QString diagnostic = gpsReceiverConfigError(type, config);
    if (error) {
        *error = std::move(diagnostic);
    }
    return config;
}

GPSBaseStationState gpsBaseStationStateFor(GPSType type, const GPSReceiverConfig& config)
{
    GPSBaseStationState state;
    if (type == GPSType::passive) {
        return state;
    }
    if (const auto* fixed = std::get_if<GPSBaseStationConfig::Fixed>(&config.base.mode)) {
        state.mode = BaseModeDefinition::Mode::BaseFixed;
        state.position = std::pair(fixed->position, static_cast<double>(fixed->accuracyMeters));
    } else if (const auto* survey = std::get_if<GPSBaseStationConfig::SurveyIn>(&config.base.mode)) {
        state.mode = BaseModeDefinition::Mode::BaseSurveyIn;
        state.surveyAccuracyLimitMeters = survey->accuracyMeters;
    } else {
        state.mode = BaseModeDefinition::Mode::BaseReceiverAveraging;
    }
    return state;
}

GPSReceiverSession::GPSReceiverSession(quint64 id, Connection connection, RuntimeScheduler* scheduler, QObject* parent)
    : QObject(parent)
    , _sessionId(id)
    , _connection(std::move(connection))
    , _scheduler(scheduler)
    , _base(gpsBaseStationStateFor(_connection.type, _connection.config))
    , _awaitingPassiveInput(_connection.role == RTKSettings::Passive && _connection.config.baudRate && !_connection.serialDevice.isEmpty())
{
    qCDebug(GPSReceiverSessionLog) << this;
}

GPSReceiverSession::~GPSReceiverSession()
{
    retire();
    qCDebug(GPSReceiverSessionLog) << this;
}

void GPSReceiverSession::markCorrectionsInterrupted()
{
    if (_correction) {
        _correction->markInterrupted();
    }
}

void GPSReceiverSession::registerCorrections(GPSCorrectionManager* manager)
{
    if (_retired || !manager) {
        return;
    }
    if (_connection.forwardsCorrections) {
        _correction = manager->openSource(GPSCorrectionSettings::LocalReceiver, _connection.sourceInstance);
    }
    if (_connection.receivesCorrections) {
        (void) connect(
            manager, &GPSCorrectionManager::correctionRouted, this, [this](GPSCorrectionSettings::CorrectionSource source, const QByteArray& frame, QDeadlineTimer deadline) {
                const bool ownOutput = source == GPSCorrectionSettings::LocalReceiver && _connection.forwardsCorrections;
                if (!_retired && _worker && !ownOutput) {
                    _worker->sendCorrection(frame, deadline);
                }
            });
    }
}

std::chrono::milliseconds GPSReceiverSession::correctionsSentFor() const
{
    return _worker ? _worker->correctionsSentFor(_scheduler->nowMs()) : std::chrono::milliseconds::zero();
}

void GPSReceiverSession::setReportsData(bool reportsData)
{
    _reportsData = reportsData;
    if (_worker) {
        _worker->setReportsData(reportsData);
    }
}

bool GPSReceiverSession::start(const GPSReceiverWorkerFactory& factory, GPSReceiverWorker::TransportFactory transportFactory)
{
    if (_retired || _worker) {
        return false;
    }
    const GPSType type = _connection.type;
    _worker = factory ? factory(std::move(transportFactory), type, _connection.config, this) : new GPSReceiverWorker(std::move(transportFactory), type, _connection.config, this);
    if (!_worker) {
        return false;
    }
    GPSReceiverWorker* const worker = _worker;
    worker->setReportsData(_reportsData);
    worker->setEndsWhenIdle(_connection.role == RTKSettings::ConfiguredBase);
    (void) connect(
        worker, &GPSReceiverWorker::finished, this,
        [this]() {
            if (!_retired) {
                emit ended(GPSConnectionError::DeviceError, {});
            }
        },
        Qt::QueuedConnection);
    (void) connect(worker, &GPSReceiverWorker::finished, worker, &QObject::deleteLater);
    const auto relay = [this, worker]<typename... Args>(void (GPSReceiverWorker::*signal)(Args...), void (GPSReceiverSession::*handler)(Args...)) {
        (void) connect(
            worker, signal, this,
            [this, handler](Args... args) {
                if (!_retired) {
                    (this->*handler)(args...);
                }
            },
            Qt::QueuedConnection);
    };
    relay(&GPSReceiverWorker::dataReceived, &GPSReceiverSession::dataReceived);
    relay(&GPSReceiverWorker::rtcmDataReceived, &GPSReceiverSession::_forwardCorrection);
    relay(&GPSReceiverWorker::satelliteInfoUpdated, &GPSReceiverSession::satelliteInfoUpdated);
    relay(&GPSReceiverWorker::positionUpdated, &GPSReceiverSession::positionUpdated);
    relay(&GPSReceiverWorker::surveyInStatusUpdated, &GPSReceiverSession::_onSurvey);
    relay(&GPSReceiverWorker::connectionError, &GPSReceiverSession::ended);
    relay(&GPSReceiverWorker::transportOpened, &GPSReceiverSession::_onTransportOpened);
    relay(&GPSReceiverWorker::receiverReady, &GPSReceiverSession::_onReady);
    relay(&GPSReceiverWorker::baudProbeStarted, &GPSReceiverSession::_onBaudProbe);
    relay(&GPSReceiverWorker::receiverDetected, &GPSReceiverSession::_onDetected);
    relay(&GPSReceiverWorker::inputDiscontinuity, &GPSReceiverSession::_onInputDiscontinuity);
    relay(&GPSReceiverWorker::inputProblem, &GPSReceiverSession::inputProblem);
    relay(&GPSReceiverWorker::positionSetupFinished, &GPSReceiverSession::positionSetupFinished);
    worker->start();
    return true;
}

void GPSReceiverSession::registerPosition(PositionManager* positionManager, GPSSourceHealth* producer, PositionManager::Receiver receiver)
{
    if (_retired || !positionManager || _position) {
        return;
    }
    auto registration = positionManager->registerReceiver(producer, _sessionId, receiver);
    // An observer that retired this session during registration leaves the registration to end here.
    if (!_retired) {
        _position = std::move(registration);
    }
}

void GPSReceiverSession::retire()
{
    if (std::exchange(_retired, true)) {
        return;
    }
    const QPointer<GPSReceiverWorker> worker = _worker;
    if (worker) {
        (void) disconnect(worker, nullptr, this, nullptr);
        // Registration observers may delete the owner; the worker must already be independent.
        worker->setParent(nullptr);
        worker->stop();
    }
    _position.reset();
    _correction.reset();
}

GPSObservation GPSReceiverSession::observation(const GPSPositionReport& report, quint64 receivedAtUs)
{
    // Late NMEA metadata can complete a position, but cannot make the original fix fresh again.
    const quint64 positionUs = report.navigation.timestampUs ? report.navigation.timestampUs : receivedAtUs;
    // A configured base position can supply the GCS position without a measured fix.
    const auto& nav = report.navigation;
    if (ready() && _firstFixMs < 0 && nav.fixType >= GPSFixQuality::Fix2D && nav.fixType <= GPSFixQuality::Static &&
        MonotonicClock::fresh(positionUs, receivedAtUs, GPSPositionReport::FRESHNESS_TIMEOUT) && QGeoCoordinate(nav.latitudeDegrees, nav.longitudeDegrees).isValid()) {
        _firstFixMs = std::max<qint64>(0, static_cast<qint64>(positionUs / 1000) - _readyMs);
    }
    if (_base.position && !_base.geoidSeparationMeters) {
        _base.geoidSeparationMeters = geoidSeparationAt(_base.position->first, nav);
    }
    auto observation = _base.position
        ? GPSObservation::fromSurveyedPosition(_base.position->first, _base.position->second, receivedAtUs, _base.geoidSeparationMeters)
        : GPSObservation::fromNavigation(report.navigation, positionUs);
    if (observation.fixQuality == GPSFixQuality::Static && _connection.forwardsCorrections) {
        // A base that supplies corrections is meant to hold its position, like one configured here.
        observation.fixQuality = GPSFixQuality::Fix3D;
    }
    observation.sessionId = _sessionId;
    return observation;
}

GPSBaseStationConfig::SurveyIn GPSReceiverSession::surveyTargets() const
{
    const auto* survey = std::get_if<GPSBaseStationConfig::SurveyIn>(&_connection.config.base.mode);
    const auto* descriptor = gpsReceiverDescriptor(family());
    if (!survey || !descriptor || _connection.role != RTKSettings::ConfiguredBase) {
        return {};
    }
    // An observation filter rejects individual samples and says nothing about the final position accuracy.
    return {.accuracyMeters = descriptor->surveyAccuracy == GPSReceiverDescriptor::SurveyAccuracy::PositionAccuracy ? survey->accuracyMeters : 0.0,
            .duration = descriptor->configurableSurveyDuration ? survey->duration : std::chrono::seconds::zero()};
}

void GPSReceiverSession::_onSurvey(const GPSSurveyReport& report)
{
    if (_connection.role != RTKSettings::ConfiguredBase) {
        return;
    }
    _base.applySurvey(report);
    emit surveyInStatusUpdated(report);
}

void GPSReceiverSession::_onBaudProbe(unsigned baud, unsigned index, unsigned count, GPSType family)
{
    if (family == GPSType::automatic || family == GPSType::passive) {
        _baudProgress = tr("Listening at %1 baud (%2 of %3)").arg(baud).arg(index).arg(count);
    } else {
        const QString protocol = gpsInputProtocolName(family);
        _baudProgress = tr("Checking %1 at %2 baud (%3 of %4)").arg(protocol.isEmpty() ? gpsReceiverName(family) : protocol).arg(baud).arg(index).arg(count);
    }
    emit baudProgressChanged();
}

void GPSReceiverSession::_onTransportOpened()
{
    if (_connection.type == GPSType::passive ? _connection.config.setUpPosition : _connection.type != GPSType::automatic) {
        _configurationStartMs = _scheduler->nowMs();
    } else if (_connection.type == GPSType::automatic || !_connection.config.baudRate) {
        _detectionStartMs = _scheduler->nowMs();
    }
    emit transportOpened();
}

void GPSReceiverSession::updateTimings(GPSReceiverDiagnostics& diagnostics) const
{
    if (_worker && receivesCorrections()) {
        diagnostics.correctionsAccepted = _worker->correctionsAccepted();
        diagnostics.correctionsDropped = _worker->correctionsDropped();
        diagnostics.correctionsExpired = _worker->correctionsExpired();
    }
    const qint64 now = _scheduler->nowMs();
    const qint64 end = ready() ? _readyMs : now;
    if (_detectionStartMs >= 0) {
        diagnostics.detectionMs = (_configurationStartMs >= 0 ? _configurationStartMs : end) - _detectionStartMs;
    }
    if (_configurationStartMs >= 0) {
        diagnostics.configurationMs = end - _configurationStartMs;
    }
    if (ready()) {
        diagnostics.firstFixMs = _firstFixMs;
        diagnostics.uptimeSeconds = (now - _readyMs) / 1000;
        const qint64 last = _worker ? _worker->lastMessageMs() : -1;
        if (last >= 0) {
            diagnostics.messageAgeSeconds = std::max<qint64>(0, now - last) / 1000;
        }
    }
}

void GPSReceiverSession::_onReady(const QString& identity, unsigned baud)
{
    _readyMs = _scheduler->nowMs();
    _baudProgress.clear();
    if (std::exchange(_identity, identity) != identity) {
        qCDebug(GPSReceiverSessionLog) << "Receiver identity:" << identity;
    }
    emit receiverReady(baud);
}

void GPSReceiverSession::_onDetected(GPSType type)
{
    if (_detectedType == type || (_connection.type != GPSType::automatic && _connection.type != GPSType::passive)) {
        return;
    }
    _detectedType = type;
    if (_connection.type == GPSType::automatic) {
        _configurationStartMs = _scheduler->nowMs();
        _baudProgress.clear();
    }
    qCDebug(GPSReceiverSessionLog) << "Detected receiver family:" << type;
    emit detectionChanged();
    _confirmPassiveInput();
}

void GPSReceiverSession::_onInputDiscontinuity()
{
    if (_connection.type == GPSType::passive && _detectedType) {
        _detectedType.reset();
        emit detectionChanged();
    }
}

void GPSReceiverSession::_confirmPassiveInput()
{
    if (!_retired && std::exchange(_awaitingPassiveInput, false)) {
        emit passiveInputConfirmed();
    }
}

std::optional<GPSFixedBaseOffset> GPSReceiverSession::rtcmOffset() const
{
    if (!_rtcmOutput.station() || !std::holds_alternative<GPSBaseStationConfig::Fixed>(_connection.config.base.mode)) {
        return std::nullopt;
    }
    using namespace std::chrono;
    const milliseconds now{_scheduler->nowMs()};
    const auto frameAge = MonotonicClock::age(milliseconds(_lastFrameMs), now);
    const auto stationAge = MonotonicClock::age(milliseconds(_rtcmOutput.positionAtMs()), now);
    if (!frameAge || *frameAge >= GPSCorrectionSelector::FRESHNESS_TIMEOUT || !stationAge || *stationAge >= RTCMStreamContent::POSITION_TIMEOUT) {
        return std::nullopt;
    }
    return _stationOffset;
}

QStringList GPSReceiverSession::unexpectedConstellations() const
{
    if (!_lastFrameMs || family() == GPSType::automatic || _connection.config.base.correctionConstellations == GPS_ALL_CORRECTION_CONSTELLATIONS) {
        return {};
    }
    const auto disabled = gpsReceiverCapabilities(family()).correctionConstellations & ~_connection.config.base.correctionConstellations;
    const auto now = _scheduler->nowMs();
    QStringList names;
    const auto check = [&](GPSCorrectionConstellation setting, GPSConstellation system) {
        if (disabled.testFlag(setting) && _rtcmOutput.repeatedObservations(system, now, GPSCorrectionSelector::FRESHNESS_TIMEOUT)) {
            names.append(gpsConstellationName(system));
        }
    };
    check(GPSCorrectionConstellation::GLONASS, GPSConstellation::GLONASS);
    check(GPSCorrectionConstellation::Galileo, GPSConstellation::Galileo);
    check(GPSCorrectionConstellation::BeiDou, GPSConstellation::BeiDou);
    check(GPSCorrectionConstellation::QZSS, GPSConstellation::QZSS);
    return names;
}

bool GPSReceiverSession::unexpectedMsmFormat() const
{
    if (family() == GPSType::automatic || !gpsReceiverCapabilities(family()).compactObservations) {
        return false;
    }
    // Only the four systems whose MSM rates the receiver configuration controls.
    constexpr std::array systems{GPSConstellation::GPS, GPSConstellation::GLONASS, GPSConstellation::Galileo, GPSConstellation::BeiDou};
    const auto now = _scheduler->nowMs();
    const uint8_t unexpected = compactObservations() ? 7 : 4;
    return std::ranges::any_of(systems, [&](GPSConstellation system) { return _rtcmOutput.repeatedMsm(system, unexpected, now, GPSCorrectionSelector::FRESHNESS_TIMEOUT); });
}

void GPSReceiverSession::_forwardCorrection(const QByteArray& data, qint64 receivedAtMs)
{
    if (_correction) {
        _correction->submit(data, receivedAtMs);
    }
    // A corrections-only stream never selects a navigation protocol.
    _confirmPassiveInput();
    // Inspect this session's output even when the user routes another source to the vehicles.
    const auto* fixed = std::get_if<GPSBaseStationConfig::Fixed>(&_connection.config.base.mode);
    if (_retired || role() != RTKSettings::ConfiguredBase || receivedAtMs < _lastFrameMs) {
        return;
    }
    if (!fixed && _connection.config.base.correctionConstellations == GPS_ALL_CORRECTION_CONSTELLATIONS && !gpsReceiverCapabilities(family()).compactObservations) {
        return;
    }
    using namespace std::chrono;
    const auto age = MonotonicClock::age(milliseconds(receivedAtMs), milliseconds(_scheduler->nowMs()));
    if (!age || *age >= GPSCorrectionSelector::FRESHNESS_TIMEOUT) {
        return;
    }
    const auto previous = _rtcmOutput.station();
    const auto previousAtMs = _rtcmOutput.positionAtMs();
    if (milliseconds(receivedAtMs - _lastFrameMs) >= GPSCorrectionSelector::FRESHNESS_TIMEOUT) {
        _rtcmOutput.clear();
    }
    _lastFrameMs = receivedAtMs;
    _rtcmOutput.record(data, receivedAtMs);
    const auto& station = _rtcmOutput.station();
    if (!fixed || (station == previous && _rtcmOutput.positionAtMs() == previousAtMs)) {
        return;
    }
    if (station) {
        // Both points already refer to the antenna. The separate height in 1006 is above the monument.
        const auto& configured = fixed->position;
        const auto& reported = station->position;
        _stationOffset = {
            .distanceMeters = GPSProtocolMath::distance(GPSProtocolMath::toEcef(configured), GPSProtocolMath::toEcef(reported)),
            .horizontalMeters = Geodesy::geodesicDistance({configured.latitudeDegrees, configured.longitudeDegrees}, {reported.latitudeDegrees, reported.longitudeDegrees}),
            .verticalMeters = reported.altitudeMeters - configured.altitudeMeters,
        };
    }
    emit rtcmPositionUpdated();
}
