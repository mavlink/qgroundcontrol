#include "GPSDriver.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QMetaEnum>
#include <QtCore/QScopeGuard>

#include "GPSDecodedData.h"
#include "GPSProtocolRuntime.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverDetector.h"
#include "GPSReceiverFamilies.h"
#include "GPSTransport.h"
#include "MonotonicClock.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSDriverLog, "GPS.GPSDriver")

namespace {

/// Names the family whose traffic arrived while another one failed to configure; empty when none did.
QString mismatchHint(const GPSReceiverSignatures& signatures, GPSType configured)
{
    const auto& match = signatures.match();
    if (!match || match->family->type == configured) {
        return {};
    }
    QString evidence = match->evidence;
    evidence[0] = evidence[0].toUpper();
    return QStringLiteral("%1 were received; this looks like a %2 receiver").arg(evidence, gpsReceiverName(match->family->type));
}

}  // namespace

struct GPSDriver::State
{
    GPSIntegrityReport integrity;
    GPSHeadingReport heading;
    GPSDecodedData::SatelliteCounts satellites;
    std::optional<GPSSatelliteReport> lastSatellites;
    uint64_t lastUsageUs = 0;
    std::vector<GPSProtocolEvent> initialPassiveReports;
    std::unique_ptr<GPSProtocolRuntime> runtime;
    /// Other families' signatures in the replies to a configured type, while it configures.
    std::unique_ptr<GPSReceiverSignatures> signatures;
    QString configurationError;
    GPSConnectionError failure = GPSConnectionError::ConfigFailed;
    unsigned configuredBaud = 0;
    bool configuring = false;
    bool baseValid = false;

    struct ReceiveCycle
    {
        GPSReceiveUpdates updates;
        bool usefulData = false;
        bool activity = false;
    };

    ReceiveCycle cycle;
};

GPSDriver::GPSDriver(GPSType type, GPSTransport& transport, const GPSReceiverConfig& config, GPSDriverSinks sinks, GPSClock clock, GPSDriverObserver observer)
    : _type(type)
    , _transport(transport)
    , _config(config)
    , _sinks(std::move(sinks))
    , _clock(std::move(clock))
    , _observer(std::move(observer))
    , _state(std::make_unique<State>())
{}

GPSDriver::~GPSDriver() = default;

const QString& GPSDriver::configurationError() const
{
    return _state->configurationError;
}

GPSConnectionError GPSDriver::configurationFailure() const
{
    return _state->configurationError.isEmpty() ? GPSConnectionError::None : _state->failure;
}

QString GPSDriver::receiverIdentity() const
{
    return _state->runtime ? _state->runtime->identity() : QString();
}

bool GPSDriver::configure()
{
    return _configure(nullptr);
}

unsigned GPSDriver::configuredBaudRate() const
{
    return _state->configuredBaud;
}

std::optional<GPSSurveyInspection> GPSDriver::inspectSurvey()
{
    GPSSurveyInspection status;
    if (!_configure(&status)) {
        return std::nullopt;
    }
    _state->runtime.reset();
    return status;
}

bool GPSDriver::setUpPosition()
{
    const bool done = _configure(nullptr, true);
    _state->runtime.reset();
    return done;
}

bool GPSDriver::_configure(GPSSurveyInspection* inspection, bool positionOutput)
{
    const bool configuresBase = !inspection && !positionOutput;
    const auto clearSurveyAction = qScopeGuard([this] { _config.surveyAction = GPSSurveyAction::Protect; });
    _state = std::make_unique<State>();
    if (!configuresBase) {
        if (_type != GPSType::ublox) {
            _state->configurationError = inspection ? QStringLiteral("Survey inspection requires a u-blox base") : QStringLiteral("Position setup requires a u-blox receiver");
            return false;
        }
        if (_config.baudRate && !gpsValidExplicitBaudRate(_config.baudRate)) {
            _state->configurationError = gpsReceiverConfigErrorText(GPSReceiverConfigError::InvalidBaudRate);
            return false;
        }
    } else if (const QString error = gpsReceiverConfigError(_type, _config); !error.isEmpty()) {
        _state->configurationError = error;
        qCWarning(GPSDriverLog) << error;
        return false;
    }
    if (configuresBase && _type != GPSType::passive) {
        const auto& mode = _config.base.mode;
        if (std::holds_alternative<GPSBaseStationConfig::Fixed>(mode)) {
            qCDebug(GPSDriverLog) << "Fixed base configured";
        } else if (const auto* averaging = std::get_if<GPSBaseStationConfig::ReceiverAveraging>(&mode)) {
            qCDebug(GPSDriverLog) << "Receiver-managed averaging maximum duration (s):" << averaging->maximumDuration.count();
        } else if (const auto* survey = std::get_if<GPSBaseStationConfig::SurveyIn>(&mode)) {
            qCDebug(GPSDriverLog) << "Survey-in accuracy (m):" << survey->accuracyMeters << "minimum duration (s):" << survey->duration.count();
        }
    }

    GPSRuntimeIO io;
    io.clock = _clock;
    io.read = [this](std::span<uint8_t> bytes, GPSDeadline deadline) {
        const auto result = _transport.read(bytes, deadline.remaining(_clock.nowUs()));
        const bool data = result.status == GPSReadStatus::Data && result.bytesRead > 0 && static_cast<size_t>(result.bytesRead) <= bytes.size();
        if (data && result.discontinuity) {
            _state->cycle = {};
            _state->initialPassiveReports.clear();
            _clearInputState();
            if (_sinks.onInputDiscontinuity) {
                _sinks.onInputDiscontinuity();
            }
        }
        _state->cycle.activity |= data;
        if (data && _state->signatures && _state->configuring) {
            _state->signatures->push(bytes.first(static_cast<size_t>(result.bytesRead)));
        }
        if (data && _observer.received) {
            _observer.received(bytes.first(static_cast<size_t>(result.bytesRead)));
        }
        return result;
    };
    io.write = [this](std::span<const uint8_t> bytes, GPSDeadline deadline) {
        // Do not submit another part of a multipart command after its absolute deadline.
        const auto remaining = deadline.remaining(_clock.nowUs());
        if (remaining == std::chrono::milliseconds::zero()) {
            return GPSWriteResult{GPSWriteStatus::TimedOut};
        }
        // The transport waits in real time; only the remaining time carries over from the driver's clock.
        const QDeadlineTimer transportDeadline =
            deadline.untilUs == UINT64_MAX ? QDeadlineTimer(QDeadlineTimer::Forever, Qt::PreciseTimer) : QDeadlineTimer(remaining, Qt::PreciseTimer);
        return _transport.write(bytes, transportDeadline);
    };
    unsigned baudrate = _config.baudRate ? _config.baudRate : _transport.fixedBaudrate();
    io.setBaudrate = [this, autoBaud = !baudrate](unsigned baud) {
        if (!_transport.setBaudrate(baud)) {
            return _transport.fatalError() ? GPSBaudStatus::Error : GPSBaudStatus::Unsupported;
        }
        // Clear after changing rate so bytes queued at the previous rate cannot identify this one.
        const bool listening = _type == GPSType::passive || (_type == GPSType::automatic && !_state->runtime);
        if (autoBaud && listening && !_transport.discardInput()) {
            return _transport.isCancelled() ? GPSBaudStatus::Cancelled : GPSBaudStatus::Error;
        }
        return GPSBaudStatus::Configured;
    };
    io.cancelToken = _transport.cancelToken();
    GPSRuntimeObserver observer;
    observer.commandFinished = _observer.commandFinished;
    observer.decoded = [this](const GPSEventBatch& batch) { _publish(batch); };
    if (!baudrate && _type != GPSType::automatic && _sinks.onBaudProbeStarted) {
        observer.baudProbeStarted = [this](unsigned baud, unsigned index, unsigned count) { _sinks.onBaudProbeStarted(baud, index, count, _type); };
    }

    if (_config.baudRate && _transport.fixedBaudrate() && _config.baudRate != _transport.fixedBaudrate()) {
        _state->configurationError = QStringLiteral("Selected baud rate differs from the transport's fixed baud rate");
        qCWarning(GPSDriverLog) << _state->configurationError;
        return false;
    }
    if (_type == GPSType::automatic) {
        return _configureDetected(std::move(io), std::move(observer), baudrate);
    }
    const GPSReceiverFamily* family = gpsReceiverFamily(_type);
    if (!family) {
        _state->configurationError = QStringLiteral("Unsupported GPS type: %1").arg(QLatin1StringView(QMetaEnum::fromType<GPSType>().valueToKey(static_cast<int>(_type))));
        qCWarning(GPSDriverLog) << "Unsupported GPS type:" << _type;
        return false;
    }
    // Without a selected rate or a fixed link rate, the family may prefer one to detection.
    if (family->autoBaudRate && !baudrate) {
        baudrate = family->autoBaudRate;
    }
    if (_type != GPSType::passive) {
        _state->signatures = std::make_unique<GPSReceiverSignatures>(gpsReceiverFamilies());
    }
    return _configureFamily(
        *family, std::move(io), std::move(observer),
        {.base = _config.base,
         .allowPersistentChanges = _config.allowPersistentChanges,
         .surveyAction = _config.surveyAction,
         .preferredBaud = _config.preferred.family == _type ? _config.preferred.baud : 0,
         .inspection = inspection,
         .expected = _config.expected,
         .positionOutput = positionOutput},
        baudrate, {});
}

bool GPSDriver::_configureDetected(GPSRuntimeIO io, GPSRuntimeObserver observer, unsigned baudrate)
{
    _state->configuring = true;
    const GPSReceiverDetection detection = GPSReceiverDetector(gpsReceiverFamilies(), io, observer.commandFinished).detect(baudrate, _config.preferred, _sinks.onBaudProbeStarted);
    _state->configuring = false;
    if (_observer.detected) {
        _observer.detected(detection, baudrate);
    }
    if (!detection.found()) {
        if (detection.error == GPSProtocolError::Protocol) {
            _state->failure = GPSConnectionError::DetectionFailed;
        }
        _state->configurationError = !detection.errorDetail.isEmpty() ? detection.errorDetail
            : detection.error == GPSProtocolError::Cancelled
            ? QStringLiteral("Receiver detection cancelled")
            : QStringLiteral("No supported receiver was identified");
        qCWarning(GPSDriverLog) << "Receiver detection failed:" << _state->configurationError;
        return false;
    }
    const GPSType detected = detection.family->type;
    const QString name = gpsReceiverName(detected);
    if (_sinks.onReceiverDetected) {
        _sinks.onReceiverDetected(detected);
    }
    if (_config.expected.family != GPSType::automatic && _config.expected.family != detected) {
        _state->failure = GPSConnectionError::DifferentReceiver;
        _state->configurationError = gpsDifferentReceiverText(name, _config.expected);
        qCWarning(GPSDriverLog).noquote() << _state->configurationError;
        return false;
    }
    bool compactFallback = false;
    const GPSReceiverConfig config = gpsReceiverConfigForDetected(detected, _config, &compactFallback);
    if (_config.base.correctionConstellations != config.base.correctionConstellations) {
        qCWarning(GPSDriverLog).noquote() << QStringLiteral("Detected %1 receiver uses its standard RTCM constellations").arg(name);
    }
    if (compactFallback) {
        qCWarning(GPSDriverLog).noquote() << QStringLiteral("Detected %1 receiver has no compact (MSM4) RTCM option; it sends its standard set").arg(name);
    }
    if (const QString error = gpsDetectedReceiverConfigError(detected, config); !error.isEmpty()) {
        _state->configurationError = error;
        qCWarning(GPSDriverLog).noquote() << error;
        return false;
    }
    // Without a fixed or selected rate, the family's baud search starts at the detected rate and moves the link to
    // the rate the family prefers.
    return _configureFamily(
        *detection.family, std::move(io), std::move(observer),
        {.base = config.base,
         .allowPersistentChanges = config.allowPersistentChanges,
         .surveyAction = config.surveyAction,
         .detectedBaud = detection.baud,
         .expected = config.expected},
        baudrate, QStringLiteral("Detected %1 receiver at %2 baud").arg(name).arg(detection.baud));
}

bool GPSDriver::_configureFamily(const GPSReceiverFamily& family, GPSRuntimeIO io, GPSRuntimeObserver observer, const GPSConfig& config, unsigned baudrate, const QString& detected)
{
    _state->runtime = std::make_unique<GPSProtocolRuntime>(family, std::move(io), std::move(observer));
    _state->configuring = true;
    const unsigned requestedBaud = baudrate;
    const bool configured = _state->runtime->configure(config, baudrate);
    _state->configuring = false;
    if (!config.inspection && _observer.configured) {
        _observer.configured(*_state->runtime, requestedBaud, baudrate);
    }
    const auto signatures = std::exchange(_state->signatures, nullptr);
    if (!configured) {
        QString error = _state->runtime->errorDetail();
        if (error.isEmpty()) {
            error = QStringLiteral("Receiver configuration failed");
        }
        const bool differentReceiver = _state->runtime->error() == GPSProtocolError::DifferentReceiver;
        // That text already names both receivers.
        if (!detected.isEmpty() && !differentReceiver) {
            error = QStringLiteral("%1: %2").arg(detected, error);
        } else if (const QString hint = signatures ? mismatchHint(*signatures, family.type) : QString(); !hint.isEmpty()) {
            error += (error.endsWith(u'.') ? QStringLiteral(" ") : QStringLiteral(". ")) + hint;
        }
        _state->configurationError = error;
        if (_state->runtime->error() == GPSProtocolError::ConsentRequired) {
            _state->failure = GPSConnectionError::ConsentRequired;
        } else if (differentReceiver) {
            _state->failure = GPSConnectionError::DifferentReceiver;
        } else if (detected.isEmpty() && _state->runtime->baudSearchExhausted()) {
            _state->failure = GPSConnectionError::DetectionFailed;
        }
        if (family.type == GPSType::passive && _state->runtime->error() == GPSProtocolError::Cancelled && _transport.isCancelled()) {
            qCDebug(GPSDriverLog) << "Passive baud scan cancelled";
        } else {
            qCWarning(GPSDriverLog) << "Driver configuration failed for type" << family.type << error;
        }
        _state->runtime.reset();
        return false;
    }
    _state->configurationError.clear();
    if (!config.inspection) {
        _state->configuredBaud = baudrate;
    }
    return true;
}

GPSReceiveResult GPSDriver::receiveOutcome(std::chrono::milliseconds timeout)
{
    if (!_state->runtime) {
        return {GPSProtocolError::InvalidArgument};
    }
    _state->cycle = {};
    _publishExpiredSatellites();
    GPSReceiveUpdates decoded;
    if (_state->initialPassiveReports.empty()) {
        decoded = _state->runtime->receive(timeout);
    } else if (!_transport.isCancelled() && !_transport.fatalError()) {
        _state->cycle.activity = true;
        for (const auto& event : std::exchange(_state->initialPassiveReports, {})) {
            _dispatch(event);
        }
    }
    _publishExpiredSatellites();
    if (_state->runtime->error() != GPSProtocolError::None) {
        return {.error = _state->runtime->error(), .updates = _state->cycle.updates, .detail = _state->runtime->errorDetail()};
    }
    if (_transport.isCancelled()) {
        return {.error = GPSProtocolError::Cancelled, .updates = _state->cycle.updates};
    }
    if (_transport.fatalError()) {
        // An empty read reports why the link failed without consuming input.
        const GPSReadResult failure = _transport.read({}, std::chrono::milliseconds::zero());
        return {.error = GPSProtocolError::Transport, .updates = _state->cycle.updates, .detail = failure.detail};
    }
    return {.liveness = _state->cycle.usefulData ? GPSReceiveLiveness::Data
                : _state->cycle.activity || decoded != GPSReceiveUpdates{}
                ? GPSReceiveLiveness::Activity
                : GPSReceiveLiveness::Idle,
            .updates = _state->cycle.updates};
}

void GPSDriver::_publish(const GPSEventBatch& batch)
{
    _state->cycle.activity |= !batch.events.empty();
    for (const auto& event : batch.events) {
        if (_observer.decoded) {
            _observer.decoded(event);
        }
        if (_state->configuring && _type == GPSType::passive) {
            // The read that identifies the baud rate can contain the only fix. Deliver it after receiverReady.
            _state->initialPassiveReports.push_back(event);
        } else {
            _dispatch(event);
        }
    }
}

void GPSDriver::_dispatch(const GPSProtocolEvent& event)
{
    std::visit([this](const auto& report) { _handle(report); }, event);
}

void GPSDriver::_handle(const GPSIntegrityReport& report)
{
    _state->integrity = report;
}

void GPSDriver::_handle(const GPSHeadingReport& report)
{
    _state->heading = report;
}

void GPSDriver::_handle(const GPSDecodedPosition& report)
{
    if (_state->configuring) {
        return;
    }
    _state->cycle.usefulData = true;
    _state->cycle.updates |= GPSReceiveUpdate::Position;
    if (_sinks.onPosition) {
        _sinks.onPosition(GPSDecodedData::position(report, _state->integrity, _clock.nowUs(), _state->heading));
    }
}

void GPSDriver::_handle(const GPSDecodedSatellites& report)
{
    if (!_state->configuring) {
        _handleSatellites(_state->satellites.update(report, _clock.nowUs()));
    }
}

void GPSDriver::_handle(const GPSDecodedSatelliteUsage& report)
{
    if (!_state->configuring) {
        // A stale position clears the displayed count before the slower satellite view expires.
        const auto previousUs = std::exchange(_state->lastUsageUs, report.timestampUs);
        if (previousUs && report.usedCount && !MonotonicClock::fresh(previousUs, report.timestampUs, GPSPositionReport::FRESHNESS_TIMEOUT)) {
            _state->lastSatellites.reset();
        }
        _handleSatellites(_state->satellites.update(report, _clock.nowUs()));
    }
}

void GPSDriver::_handleSatellites(const GPSSatelliteReport& report)
{
    _state->cycle.usefulData = true;
    _state->cycle.updates |= GPSReceiveUpdate::Satellites;
    _publishSatellites(report);
}

void GPSDriver::_handle(const GPSSurveyReport& report)
{
    _state->baseValid = report.isComplete();
    _state->cycle.usefulData = true;
    if (_sinks.onSurveyIn) {
        _sinks.onSurveyIn(report);
    }
}

void GPSDriver::_handle(const GPSRTCMFrame& report)
{
    // A previous setup can leave RTCM running while the new base is still surveying.
    if (_state->configuring || (!_state->baseValid && gpsRequiresValidBaseForCorrections(_state->runtime->family().type))) {
        return;
    }
    _state->cycle.usefulData = true;
    if (_sinks.onRTCM) {
        _sinks.onRTCM(report);
    }
}

void GPSDriver::_handle(const GPSInputProtocol& report)
{
    _clearInputState();
    if (_sinks.onReceiverDetected) {
        _sinks.onReceiverDetected(report.family);
    }
}

void GPSDriver::_clearInputState()
{
    // The next fix belongs to this protocol even if the previous input's diagnostics are still fresh.
    _state->integrity = {};
    _state->heading = {};
    _state->satellites = {};
    _state->lastUsageUs = 0;
    if (_state->lastSatellites) {
        _publishSatellites({});
    }
}

void GPSDriver::_publishExpiredSatellites()
{
    if (const auto expired = _state->satellites.expire(_clock.nowUs())) {
        // Cache retirement is a notification, not new receiver traffic or navigation liveness.
        _publishSatellites(*expired);
    }
}

void GPSDriver::_publishSatellites(const GPSSatelliteReport& report)
{
    // Count-only usage can repeat every fix while the satellite view stays unchanged.
    if (_state->lastSatellites == report) {
        return;
    }
    _state->lastSatellites = report;
    if (_sinks.onSatelliteInfo) {
        _sinks.onSatelliteInfo(report);
    }
}
