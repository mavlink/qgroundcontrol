#include "SessionVideoReceiver.h"

#include <chrono>
#include <optional>

#include <QtCore/QUrl>

#include "QGCNetworkHelper.h"

namespace {

/// On top of the timeout, for a server's first packet and for a session's first picture: FFmpeg may probe a stream for
/// up to 5 s (its default analyzeduration) before it decodes, and decoding starts at the stream's next keyframe, which
/// a camera may send seconds apart.
constexpr std::chrono::milliseconds kSessionFirstFrameGrace{5000};
/// The watchdog finds a stall up to a sample after the timeout, and the session's own timeout must run out later still.
constexpr std::chrono::milliseconds kNetworkTimeoutMargin{2000};

}  // namespace

SessionVideoReceiver::SessionVideoReceiver(LogCategory log, PacketsNoted packetsNoted, QObject* parent, RuntimeScheduler* scheduler)
    : VideoReceiver(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _supervisor(new StreamSupervisor(this, StreamSupervisor::kDefaultBackoff, _scheduler))
    , _sampleTask(_scheduler, this)
    , _statsSampler(*_supervisor, [this] { return _scheduler->nowMs(); })
    , _watchdog(_scheduler)
    , _log(log)
    , _packetsNoted(packetsNoted)
    , _certificateCheck(nullptr, _scheduler)
{
    (void) connect(_supervisor, &StreamSupervisor::stateChanged, this, [this](State state) {
        if (state == State::Streaming) {
            _reportTrustedCertificate();
        }
        setState(state);
    });
    (void) connect(_supervisor, &StreamSupervisor::reconnectDue, this, &SessionVideoReceiver::start);
    (void) connect(&_certificateCheck, &StreamCertificateCheck::finished, this, &SessionVideoReceiver::_onCertificateChecked);
}

void SessionVideoReceiver::onConfigChanged()
{
    // autoReconnect alone applies at once: a reconnect it no longer allows is dropped.
    if ((hasSession() || _certificateCheck.running() || _supervisor->reconnectPending()) && config().sameStreamAs(_sessionConfig)) {
        if (_supervisor->autoReconnectChanged(config().autoReconnect) == StreamSupervisor::AutoReconnectChange::Halted) {
            _onHalted(_supervisor->lastFailure());
        }
        return;
    }
    startOver();
}

void SessionVideoReceiver::onActiveChanged()
{
    if (!active()) {
        endRecording();
    }
    startOver();
}

void SessionVideoReceiver::onRestartRequested()
{
    startOver();
}

void SessionVideoReceiver::onReconnectRequested()
{
    _supervisor->reconnectNow();
}

void SessionVideoReceiver::onStartRecording(const QString& file, FileFormat format, const RecordingEncoding& encoding)
{
    if (_supervisor->halted()) {
        emit errorOccurred(recordingStoppedStreamMessage());
        return;
    }
    beginRecording(file, format, encoding);
}

void SessionVideoReceiver::onStopRecording()
{
    endRecording();
}

void SessionVideoReceiver::startOver()
{
    _supervisor->startOver();
    start();
}

void SessionVideoReceiver::start()
{
    _stopSession();
    if (!active() || config().uri.isEmpty()) {
        _supervisor->stop();
        return;
    }
    if (!VideoStreamUri::ffmpegSource(config().uri)) {
        qCWarning(_log) << name() << "can't play" << redactedUri();
        const QString message = tr("Unable to play the video stream %1.").arg(redactedUri());
        (void) _supervisor->sessionFailed(message, StreamSupervisor::Failure::Permanent, config().autoReconnect);
        _onHalted(message);
        return;
    }
    _supervisor->sessionStarted();
    openWhenReady();
}

void SessionVideoReceiver::open()
{
    // Stopped or restarted meanwhile: that start() reported or opens it.
    const std::optional<VideoStreamUri::FFmpegSource> source = VideoStreamUri::ffmpegSource(config().uri);
    if (hasSession() || _certificateCheck.running() || !active() || !source) {
        return;
    }

    _sessionConfig = config();
    if (canTrustCertificate() && _trustedServer.certificate.isNull() && !_certificateChecked && !_sessionConfig.trustedCertificate.isEmpty()) {
        _checkCertificate(QString());
        return;
    }
    // A UDP port waits for its sender for as long as it takes; a server that sends nothing has failed.
    const bool listens = source->transport && VideoStreamUri::listens(*source->transport);
    const bool serverWatched = (_packetsNoted == PacketsNoted::Yes) && !listens;
    _watchdog.start(_sessionConfig.timeout, serverWatched ? std::optional(kSessionFirstFrameGrace) : std::nullopt, {.timeouts = 1, .firstFrameGrace = kSessionFirstFrameGrace});
    const qint64 now = _watchdog.now();
    _watchdog.startSinkClock(now);
    // Starts the clock of the first packet now, rather than with the first sample.
    (void) _watchdog.check(now, false);
    // Before the session opens its sockets, so its own timeout can't run out sooner than this one.
    _openedAtMs = now;
    qCDebug(_log) << name() << "playing" << redactedUri();
    // Before the session, which may fail as it opens.
    (void) _sampleTask.scheduleRepeating(_sampleInterval, [this] { _sample(); });
    openSession(*source);
}

void SessionVideoReceiver::_stopSession()
{
    _sampleTask.cancel();
    _certificateCheck.cancel();
    closeSession();
    _trustedServer = {};
    _certificateChecked = false;
    (void) _statsSampler.reset();
    setDecoding(false);
    setStats(_statsSampler.stats());
}

void SessionVideoReceiver::noteShownFrame(const QVideoFrame& frame)
{
    (void) _watchdog.noteSinkFrame(_watchdog.now());
    setVideoSize(presentedSize(frame));
    _supervisor->sessionStreaming();
    setDecoding(true);
}

std::chrono::milliseconds SessionVideoReceiver::networkTimeout() const
{
    return _sessionConfig.timeout + kNetworkTimeoutMargin;
}

QString SessionVideoReceiver::redactedUri() const
{
    return QGCNetworkHelper::redactedUrlForLogging(config().uri);
}

std::chrono::milliseconds SessionVideoReceiver::_sessionAge() const
{
    return std::chrono::milliseconds(_watchdog.now() - _openedAtMs);
}

bool SessionVideoReceiver::_awaitingSender() const
{
    const std::optional<VideoStreamUri::Transport> transport = VideoStreamUri::transportFor(QUrl(_sessionConfig.uri));
    // A session that ends sooner than its timeout didn't run out of patience: its port is taken, or it can't play.
    return transport && VideoStreamUri::listens(*transport) && (_supervisor->phase() == StreamSupervisor::Phase::Connecting) && (_sessionAge() >= _sessionConfig.timeout);
}

void SessionVideoReceiver::fail(const QString& reason, bool permanent)
{
    if (!hasSession()) {
        return;
    }
    if (!permanent && _awaitingSender()) {
        // FFmpeg gives up on a silent port; a backoff would leave it unbound when the stream starts.
        qCDebug(_log) << name() << "no stream yet, listening on:" << reason;
        start();
        return;
    }
    // A server that refuses the connection, or whose certificate is refused, does so before the session times out.
    const QUrl url(_sessionConfig.uri);
    const bool certificateInDoubt = !permanent && _trustedServer.certificate.isNull() && StreamCertificateCheck::appliesTo(url) &&
        (_supervisor->phase() == StreamSupervisor::Phase::Connecting) && (_sessionAge() < _sessionConfig.timeout);
    _stopSession();
    if (certificateInDoubt) {
        _checkCertificate(reason);
        return;
    }
    _sessionFailed(tr("Video stream failed: %1").arg(reason), reason, permanent);
}

void SessionVideoReceiver::_checkCertificate(const QString& failure)
{
    _uncheckedFailure = failure;
    _certificateCheck.start(QUrl(_sessionConfig.uri), canTrustCertificate() ? config().certificatePolicy() : StreamCertificateTrust::Policy{}, _sessionConfig.timeout);
}

void SessionVideoReceiver::_onCertificateChecked(const StreamCertificateCheck::Result& result)
{
    using StreamCertificateTrust::Verdict;

    if (result.verdict != Verdict::Accepted) {
        // No use in telling of a setting that this receiver doesn't follow.
        _sessionFailed(refusedCertificateMessage(canTrustCertificate() ? result.verdict : Verdict::NotTrusted), result.reason, true);
    } else if (!result.certificate.isNull()) {
        qCDebug(_log) << name() << "accepting the server's self-signed certificate:" << result.reason;
        // The supervisor is still connecting.
        _trustedServer = result;
        openWhenReady();
    } else if (_uncheckedFailure.isEmpty() && result.failure.isEmpty()) {
        _certificateChecked = true;
        openWhenReady();
    } else {
        const QString& reason = _uncheckedFailure.isEmpty() ? result.failure : _uncheckedFailure;
        _sessionFailed(tr("Video stream failed: %1").arg(reason), reason, false);
    }
}

void SessionVideoReceiver::_reportTrustedCertificate()
{
    if (!_trustedServer.certificate.isNull() && config().trustedCertificate.isEmpty()) {
        emit certificateTrusted(StreamCertificateTrust::endpoint(QUrl(_sessionConfig.uri)), StreamCertificateTrust::digest(_trustedServer.certificate));
    }
}

void SessionVideoReceiver::_sessionFailed(const QString& message, const QString& reason, bool permanent)
{
    const StreamSupervisor::FailureOutcome outcome =
        _supervisor->sessionFailed(message, permanent ? StreamSupervisor::Failure::Permanent : StreamSupervisor::Failure::Transient, config().autoReconnect);
    if (outcome.halted) {
        qCDebug(_log) << name() << "failed:" << reason;
        _onHalted(message);
    } else {
        qCDebug(_log) << name() << "failed, reconnecting in" << outcome.reconnectDelay << ":" << reason;
    }
}

void SessionVideoReceiver::_onHalted(const QString& message)
{
    endRecording();
    emit errorOccurred(message);
}

void SessionVideoReceiver::_sample()
{
    if (!hasSession()) {
        return;
    }
    const StreamWatchdog::Result stalled = _watchdog.check(_watchdog.now(), pictureDue());
    switch (stalled.stall) {
    case StreamWatchdog::Stall::None:
        break;
    case StreamWatchdog::Stall::Source:
        fail(tr("no video received for %1 s").arg(stalled.silentMs / 1000));
        return;
    case StreamWatchdog::Stall::Decoder:
        fail(tr("no picture for %1 s").arg(stalled.silentMs / 1000));
        return;
    }
    sampleSession();
}
