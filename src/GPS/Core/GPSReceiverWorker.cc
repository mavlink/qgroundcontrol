#include "GPSReceiverWorker.h"

#include <algorithm>
#include <span>
#include <utility>

#include "GPSDeadline.h"
#include "GPSDriver.h"
#include "GPSInputMonitor.h"
#include "GPSTransport.h"
#include "MonotonicClock.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSReceiverWorkerLog, "GPS.Receiver.GPSReceiverWorker")

GPSReceiverWorker::GPSReceiverWorker(TransportFactory transportFactory, GPSType type, const GPSReceiverConfig& config, QObject* parent, GPSClock clock)
    : QObject(parent)
    , _transportFactory(std::move(transportFactory))
    , _type(type)
    , _config(config)
    , _clock(std::move(clock))
{
    qCDebug(GPSReceiverWorkerLog) << this;
}

GPSReceiverWorker::~GPSReceiverWorker()
{
    // Owners delete a started worker only after finished(); joining here covers direct destruction.
    stop();
    (void) wait();
}

void GPSReceiverWorker::start()
{
    if (_thread) {
        return;
    }
    _thread.reset(QThread::create([this] { _runSession(); }));
    _thread->setObjectName(QStringLiteral("GPSReceiverWorker"));
    (void) connect(_thread.get(), &QThread::finished, this, &GPSReceiverWorker::finished, Qt::QueuedConnection);
    _thread->start();
}

void GPSReceiverWorker::stop()
{
    _acceptsCorrections = false;
    _cancelSource.cancel();
}

void GPSReceiverWorker::reportReady(const QString& identity, unsigned baud)
{
    _acceptsCorrections = _type == GPSType::passive;
    emit receiverReady(identity, baud);
}

void GPSReceiverWorker::sendCorrection(const QByteArray& frame, QDeadlineTimer deadline)
{
    // Bound the queued calls separately from the link's device buffer.
    if (!_acceptsCorrections || frame.isEmpty()) {
        ++_correctionsDropped;
        return;
    }
    if (_postedCorrectionBytes.fetch_add(frame.size()) > GPSTransport::CORRECTION_BUFFER_BYTES - frame.size()) {
        _postedCorrectionBytes -= frame.size();
        ++_correctionsDropped;
        return;
    }
    emit correctionQueued(frame, deadline);
}

void GPSReceiverWorker::recordCorrectionResult(qsizetype bytes, CorrectionResult result, qint64 nowMs)
{
    _postedCorrectionBytes -= bytes;
    switch (result) {
    case CorrectionResult::Accepted:
        if (correctionsSentFor(nowMs) == std::chrono::milliseconds::zero()) {
            _sendingSinceMs = nowMs;
        }
        _lastSentMs = nowMs;
        ++_correctionsAccepted;
        break;
    case CorrectionResult::Dropped:
        ++_correctionsDropped;
        break;
    case CorrectionResult::Expired:
        ++_correctionsExpired;
        break;
    }
}

void GPSReceiverWorker::_acceptedCorrectionExpired()
{
    --_correctionsAccepted;
    ++_correctionsExpired;
    // A receiver that misses corrections cannot be expected to use them, so the run starts over.
    _lastSentMs = -1;
}

std::chrono::milliseconds GPSReceiverWorker::correctionsSentFor(qint64 nowMs) const
{
    constexpr std::chrono::milliseconds MAX_PAUSE{10000};
    const qint64 last = _lastSentMs;
    if (last < 0 || std::chrono::milliseconds(nowMs - last) > MAX_PAUSE) {
        return std::chrono::milliseconds::zero();
    }
    return std::chrono::milliseconds(std::max<qint64>(0, nowMs - _sendingSinceMs));
}

void GPSReceiverWorker::setEndsWhenIdle(bool endsWhenIdle)
{
    if (!_thread) {
        _endsWhenIdle = endsWhenIdle;
    }
}

bool GPSReceiverWorker::wait(QDeadlineTimer deadline)
{
    return !_thread || _thread->wait(deadline);
}

void GPSReceiverWorker::_runSession()
{
    // Keep factory captures alive until the transport is destroyed, including on early returns.
    auto transportFactory = std::exchange(_transportFactory, {});
    const GPSCancelToken cancelToken = _cancelSource.token();
    if (cancelToken.isCancelled()) {
        return;
    }

    auto transport = transportFactory ? transportFactory(cancelToken) : nullptr;
    if (cancelToken.isCancelled()) {
        return;
    }
    const GPSOpenResult opened = transport ? transport->open() : GPSOpenResult{};
    if (opened.status != GPSOpenStatus::Opened) {
        if (!cancelToken.isCancelled()) {
            const auto error = opened.status == GPSOpenStatus::PermissionDenied ? GPSConnectionError::PermissionDenied : GPSConnectionError::OpenFailed;
            emit connectionError(error, opened.detail);
        }
        return;
    }
    if (cancelToken.isCancelled()) {
        return;
    }

    emit transportOpened();
    GPSDeadline inactiveAt{0};
    const auto usefulDataReceived = [this, &inactiveAt] { inactiveAt = GPSDeadline::after(_clock.nowUs(), IDLE_SESSION_TIMEOUT); };
    const auto inactiveFor = [this, &inactiveAt] { return inactiveAt.remaining(_clock.nowUs()); };
    GPSDriverSinks sinks;
    sinks.onPosition = [this](const GPSPositionReport& message) { emit positionUpdated(message); };
    sinks.onSatelliteInfo = [this](const GPSSatelliteReport& message) { emit satelliteInfoUpdated(message); };
    sinks.onRTCM = [this](const GPSRTCMFrame& frame) { emit rtcmDataReceived(frame.bytes, static_cast<qint64>(frame.receivedAtUs / 1000)); };
    sinks.onSurveyIn = [this](const GPSSurveyReport& report) { emit surveyInStatusUpdated(report); };
    sinks.onBaudProbeStarted = [this](unsigned baud, unsigned index, unsigned count, GPSType family) { emit baudProbeStarted(baud, index, count, family); };
    GPSInputMonitor inputMonitor(USEFUL_DATA_TIMEOUT);
    bool identified = false;
    sinks.onInputDiscontinuity = [this, &identified, &inputMonitor] {
        identified = false;
        inputMonitor.reset(_clock.nowUs());
        emit inputDiscontinuity();
    };
    sinks.onReceiverDetected = [this, &identified](GPSType type) {
        identified = true;
        emit receiverDetected(type);
    };

    // A receive can publish a report before it blocks again or ends in cancellation.
    // Timestamp decoded traffic independently of the stricter navigation liveness check.
    GPSDriverObserver observer;
    observer.decoded = [this](const GPSProtocolEvent&) { recordDecodedMessage(static_cast<qint64>(_clock.nowUs() / 1000)); };
    observer.received = [this](std::span<const uint8_t> bytes) {
        if (reportsData()) {
            emit dataReceived(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())));
        }
    };
    if (_type == GPSType::passive && _config.setUpPosition) {
        // The rate the receiver was last heard at saves a search. Without one, the receiver is polled at every rate.
        const uint32_t baud = _config.baudRate ? _config.baudRate : _config.preferred.baud;
        GPSDriver setup(GPSType::ublox, *transport, {.baudRate = baud}, {}, _clock, observer);
        const bool done = setup.setUpPosition();
        if (cancelToken.isCancelled()) {
            return;
        }
        emit positionSetupFinished(done ? QString() : setup.configurationError());
    }
    GPSDriver driver(_type, *transport, _config, std::move(sinks), _clock, std::move(observer));

    if (!driver.configure()) {
        if (!cancelToken.isCancelled()) {
            emit connectionError(driver.configurationFailure(), driver.configurationError());
        }
        return;
    }
    if (cancelToken.isCancelled()) {
        return;
    }
    // Runs on this thread while a read waits, and never after the transport is gone.
    QObject correctionContext;
    if (_type == GPSType::passive) {
        transport->setCorrectionExpiredHandler([this] { _acceptedCorrectionExpired(); });
        (void) connect(
            this, &GPSReceiverWorker::correctionQueued, &correctionContext,
            [this, link = transport.get(), dropped = false](const QByteArray& frame, QDeadlineTimer deadline) mutable {
                const bool accepted = link->queueCorrection(frame, deadline);
                const auto result = accepted ? CorrectionResult::Accepted : deadline.hasExpired() ? CorrectionResult::Expired : CorrectionResult::Dropped;
                recordCorrectionResult(frame.size(), result, static_cast<qint64>(_clock.nowUs() / 1000));
                if (result == CorrectionResult::Dropped && !std::exchange(dropped, true)) {
                    qCWarning(GPSReceiverWorkerLog) << "The link to the receiver is too slow for all corrections; leaving some out";
                }
            },
            Qt::QueuedConnection);
    }
    reportReady(driver.receiverIdentity(), driver.configuredBaudRate());

    usefulDataReceived();
    inputMonitor.reset(_clock.nowUs());
    bool silent = false;
    bool cancelled = false;
    GPSReceiveResult failure{GPSProtocolError::Transport};
    while (!cancelToken.isCancelled() && !transport->fatalError() && (!_endsWhenIdle || inactiveFor() > std::chrono::milliseconds::zero())) {
        const auto timeout = _endsWhenIdle ? std::min(RECEIVE_TIMEOUT, inactiveFor()) : RECEIVE_TIMEOUT;
        auto result = driver.receiveOutcome(timeout);
        if (result.liveness == GPSReceiveLiveness::Data) {
            usefulDataReceived();
        }
        if (result.terminal()) {
            failure = std::move(result);
            break;
        }
        if (result.error == GPSProtocolError::Cancelled) {
            cancelled = true;
            break;
        }
        if (_endsWhenIdle) {
            const bool silentNow = inactiveFor() <= IDLE_SESSION_TIMEOUT - USEFUL_DATA_TIMEOUT;
            if (std::exchange(silent, silentNow) != silentNow) {
                emit inputProblem(silentNow ? GPSInputProblem::NoData : GPSInputProblem::None);
            }
        } else if (inputMonitor.update(result, identified, _clock.nowUs())) {
            emit inputProblem(inputMonitor.problem());
        }
    }
    _acceptsCorrections = false;
    if (!cancelToken.isCancelled() && !cancelled) {
        emit connectionError(
            failure.error == GPSProtocolError::Protocol || failure.error == GPSProtocolError::ConsentRequired ? GPSConnectionError::ProtocolError : GPSConnectionError::DeviceError,
            failure.detail);
    }

    qCDebug(GPSReceiverWorkerLog) << "Exiting GPS thread";
}
