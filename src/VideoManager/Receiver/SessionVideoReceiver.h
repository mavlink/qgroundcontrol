#pragma once

#include <chrono>
#include <cstdint>

#include <QtCore/QLoggingCategory>

#include "ScheduledTask.h"
#include "StreamCertificateCheck.h"
#include "StreamSupervisor.h"
#include "StreamWatchdog.h"
#include "VideoReceiver.h"
#include "VideoStreamStatsSampler.h"
#include "VideoStreamUri.h"

/// A VideoReceiver that plays its stream through FFmpeg, in sessions it runs from its own thread: what the Qt
/// Multimedia and FFmpeg receivers share. A session is one connection to the stream, opened for what
/// VideoStreamUri::ffmpegSource() makes of the config's URI. The backend opens and closes it, shows its pictures and
/// records them; this class decides when:
///
/// - A session runs while the receiver is active with a URI FFmpeg can open. A user start, stop or restart, a config
///   with another stream, or the backend (startOver()) starts it over.
/// - A session that fails (fail()), or that its StreamWatchdog finds stalled, ends. The StreamSupervisor then
///   reconnects after 1 s, doubling up to 30 s, while autoReconnect is on, and the stream stops with errorOccurred()
///   otherwise, which also ends its recording. A UDP port nobody sends to yet hasn't failed: once FFmpeg gives up on
///   it, a new session listens at once. An rtsps:// stream that didn't open stops for good, with a message that says
///   so, when its server's certificate isn't trusted (StreamCertificateCheck). One that is accepted though self-signed
///   has a new session open at once, for that certificate alone, of a backend that can (canTrustCertificate()). Once
///   that certificate is saved, the server is asked for it before the session, which would fail without it.
/// - Once a second while a session runs, the watchdog is asked, and then the backend for its stats (sampleSession()).
///
/// The watchdog's sink frames are the pictures at the output, which the backend notes (noteShownFrame()): one
/// is due within the config's timeout while pictureDue(), 5 s more for a session's first. Its source frames are the
/// stream's packets, for a backend that notes them: without one for the timeout the stream has stalled, and a server
/// has 5 s more for its first.
class SessionVideoReceiver : public VideoReceiver
{
    Q_OBJECT

protected:
    /// The backend's logging category: Q_DECLARE_LOGGING_CATEGORY()'s function.
    using LogCategory = const QLoggingCategory& (*)();

    /// Whether the backend notes the stream's packets as they arrive (_watchdog.noteSourceFrame()).
    enum class PacketsNoted : uint8_t
    {
        No,
        Yes,
    };

    SessionVideoReceiver(LogCategory log, PacketsNoted packetsNoted, QObject* parent, RuntimeScheduler* scheduler = nullptr);

    void onConfigChanged() final;
    void onActiveChanged() final;
    void onRestartRequested() final;
    void onReconnectRequested() final;
    void onStartRecording(const QString& file, FileFormat format, const RecordingEncoding& encoding) final;
    void onStopRecording() final;

    /// A session is open.
    virtual bool hasSession() const = 0;
    /// Has open() called for the session start() started: now, or once what the last session held is free.
    virtual void openWhenReady() = 0;
    /// Whether openSession() can have _trustedServer's certificate accepted.
    virtual bool canTrustCertificate() const { return false; }
    /// Opens a session that plays @p source as _sessionConfig says. The watchdog watches it already.
    virtual void openSession(const VideoStreamUri::FFmpegSource& source) = 0;
    /// Ends the session, if any, without waiting for it: no picture from it any more, and what it counted is forgotten.
    virtual void closeSession() = 0;
    /// The session owes the output pictures.
    virtual bool pictureDue() const = 0;
    /// Once a second while a session runs that hasn't stalled: its stats, and what else it does that often.
    virtual void sampleSession() = 0;
    /// startRecording() of a stream that hasn't stopped for good.
    virtual void beginRecording(const QString& file, FileFormat format, const RecordingEncoding& encoding) = 0;
    /// Ends the recording, if any.
    virtual void endRecording() = 0;

    /// A user start, stop or restart, or a new config: the backoff and the reconnect count start over.
    virtual void startOver();
    /// Starts a new session when the stream should run; stops it otherwise.
    void start();
    /// Opens the session start() started, unless the stream stopped meanwhile: for openWhenReady().
    void open();
    /// The session failed for @p reason: reconnects with backoff, or stops and reports it; a @p permanent failure
    /// always stops. One still awaiting its sender starts anew instead.
    void fail(const QString& reason, bool permanent = false);
    /// @p frame, of the current session, is at the output: the stream plays, and is decoded.
    void noteShownFrame(const QVideoFrame& frame);
    /// How long the session's reads from the network may wait: longer than the watchdog does. FFmpeg answers its own
    /// timeout with the last frame its parser held, which would pass for a stream that plays and start the wait over.
    std::chrono::milliseconds networkTimeout() const;
    /// The URI without its credentials, for logs and messages.
    QString redactedUri() const;

    RuntimeScheduler* const _scheduler;
    StreamSupervisor* const _supervisor;
    std::chrono::milliseconds _sampleInterval{1000};
    ScheduledTask _sampleTask;
    VideoStreamStatsSampler _statsSampler;
    /// The config the session started with.
    Config _sessionConfig;
    /// Of the current session.
    StreamWatchdog _watchdog;
    /// The server the current session is for, when only its self-signed certificate, which was accepted, is to be
    /// trusted; no certificate otherwise.
    StreamCertificateCheck::Result _trustedServer;

private:
    /// Ends the session: no picture or stats.
    void _stopSession();
    /// The session listens on a UDP port, for at least its timeout, and no stream has arrived.
    bool _awaitingSender() const;
    /// The session, which has ended, failed with @p message for the user and @p reason for the log.
    void _sessionFailed(const QString& message, const QString& reason, bool permanent);
    void _checkCertificate(const QString& failure);
    void _onCertificateChecked(const StreamCertificateCheck::Result& result);
    /// Tells of _trustedServer's certificate, now that the stream plays, unless it was trusted before.
    void _reportTrustedCertificate();
    /// The stream has stopped for good, until it is started over: ends its recording and reports @p message.
    void _onHalted(const QString& message);
    void _sample();
    /// How long ago the session was opened.
    std::chrono::milliseconds _sessionAge() const;

    const LogCategory _log;
    const PacketsNoted _packetsNoted;
    qint64 _openedAtMs = 0;
    /// Runs between a session's failure and what follows from it, which _uncheckedFailure is the reason for, or ahead
    /// of a session, when that is empty.
    StreamCertificateCheck _certificateCheck;
    QString _uncheckedFailure;
    /// The session's server presented a certificate that needs no saved one.
    bool _certificateChecked = false;
};
