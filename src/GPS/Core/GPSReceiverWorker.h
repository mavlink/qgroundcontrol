#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>

#include "GPSCancellation.h"
#include "GPSClock.h"
#include "GPSConnectionErrors.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverReports.h"
#include "GPSType.h"

class GPSTransport;

/// One receiver session hosted on a dedicated thread. The object lives on its creator's thread;
/// only the session body runs on that thread, which it owns and joins before destruction.
class GPSReceiverWorker : public QObject
{
    Q_OBJECT

    friend class GPSReceiverWorkerTest;
    friend class GPSReceiverTest;

public:
    /// Consumed on the worker thread, so transport construction, I/O and destruction share that thread.
    using TransportFactory = std::function<std::unique_ptr<GPSTransport>(GPSCancelToken)>;

    /// The session's receive deadlines and inactivity limit run on @a clock; the default is the steady clock.
    GPSReceiverWorker(TransportFactory transportFactory, GPSType type, const GPSReceiverConfig& config, QObject* parent = nullptr, GPSClock clock = {});
    ~GPSReceiverWorker() override;

    /// Starts the session once; later calls are ignored.
    // Virtual so the receiver suites' scripted worker can emit signals without a worker thread.
    virtual void start();

    /// Requests cooperative cancellation. Network waits and serial reads wake at once; serial writes observe it within
    /// their polling interval.
    virtual void stop();

    /// Waits for the worker to exit; returns true at once when the session never started.
    bool wait(QDeadlineTimer deadline = QDeadlineTimer(QDeadlineTimer::Forever));

    /// Configured receivers must keep producing data; passive links stay open while the receiver is silent. Ignored
    /// once the session started, as its worker reads the setting.
    void setEndsWhenIdle(bool endsWhenIdle);

    /// Posts one RTCM frame to a ready passive receiver. The deadline includes time waiting for the worker.
    void sendCorrection(const QByteArray& frame, QDeadlineTimer deadline);

    /// Transport admission, not confirmation that a receiver used the corrections.
    qint64 correctionsAccepted() const { return _correctionsAccepted.load(); }
    qint64 correctionsDropped() const { return _correctionsDropped.load(); }
    qint64 correctionsExpired() const { return _correctionsExpired.load(); }
    std::chrono::milliseconds correctionsSentFor(qint64 nowMs) const;

    /// Whether received bytes are reported with dataReceived(). May change during the session.
    void setReportsData(bool reportsData) { _reportsData.store(reportsData, std::memory_order_relaxed); }
    bool reportsData() const { return _reportsData.load(std::memory_order_relaxed); }

    /// Sampled by the receiver's existing poll, without queueing a signal for every message.
    qint64 lastMessageMs() const { return _lastMessageMs.load(std::memory_order_relaxed); }

    /// Longest wait for one read before the session re-checks cancellation.
    static constexpr std::chrono::milliseconds RECEIVE_TIMEOUT{1200};
    /// Warn after this long without useful base data or without a position from a passive receiver.
    static constexpr std::chrono::milliseconds USEFUL_DATA_TIMEOUT = 3 * RECEIVE_TIMEOUT;
    /// Reconnecting configures the base again and restarts its survey. Give a quiet link time to recover first.
    static constexpr std::chrono::seconds IDLE_SESSION_TIMEOUT{30};

signals:
    void transportOpened();
    /// Carries sendCorrection() to the session thread.
    void correctionQueued(const QByteArray& frame, QDeadlineTimer deadline);
    /// Bytes as the receiver sent them, when setReportsData() asks for them.
    void dataReceived(const QByteArray& data);
    void satelliteInfoUpdated(const GPSSatelliteReport& message);
    void positionUpdated(const GPSPositionReport& report);
    /// RTCM output the receiver sent, stamped with the steady clock when it was read.
    void rtcmDataReceived(const QByteArray& message, qint64 receivedAtMs);
    void surveyInStatusUpdated(const GPSSurveyReport& report);
    /// @a detail is the transport's or the protocol's diagnostic, or empty when it gave none.
    void connectionError(GPSConnectionError error, const QString& detail = {});
    /// The family a GPSType::automatic session detected, before it configures the receiver, or the protocol a passive
    /// session's input carries (GPSDriverSinks::onReceiverDetected).
    void receiverDetected(GPSType type);
    /// A passive stream lost continuity. Its protocol must be identified again.
    void inputDiscontinuity();
    /// The position setup that GPSReceiverConfig::setUpPosition asked for ended, before the session starts listening.
    /// @a error says why it failed; the session goes on either way.
    void positionSetupFinished(const QString& error);
    void baudProbeStarted(unsigned baud, unsigned index, unsigned count, GPSType family);
    /// NoData for a silent base, or why a passive receiver has no position. None on recovery.
    void inputProblem(GPSInputProblem problem);
    /// identity is the receiver model and firmware, or empty when the family does not report them.
    void receiverReady(const QString& identity = {}, unsigned baud = 0);
    /// Delivered on this object's thread once the session thread has finished.
    void finished();

protected:
    enum class CorrectionResult
    {
        Accepted,
        Dropped,
        Expired
    };
    void recordCorrectionResult(qsizetype bytes, CorrectionResult result, qint64 nowMs);
    void recordDecodedMessage(qint64 receivedAtMs) { _lastMessageMs.store(receivedAtMs, std::memory_order_relaxed); }
    void reportReady(const QString& identity, unsigned baud);

private:
    void _runSession();
    /// Takes back an accepted correction, which its link could not send in time.
    void _acceptedCorrectionExpired();

    std::unique_ptr<QThread> _thread;
    TransportFactory _transportFactory;
    GPSType _type;
    GPSCancelSource _cancelSource;
    bool _endsWhenIdle = true;
    GPSReceiverConfig _config{};
    GPSClock _clock;
    std::atomic<bool> _acceptsCorrections{false};
    std::atomic<qint64> _postedCorrectionBytes{0};
    std::atomic<qint64> _correctionsAccepted{0};
    std::atomic<qint64> _correctionsDropped{0};
    std::atomic<qint64> _correctionsExpired{0};
    std::atomic<qint64> _sendingSinceMs{0};
    std::atomic<qint64> _lastSentMs{-1};
    std::atomic<qint64> _lastMessageMs{-1};
    std::atomic<bool> _reportsData{false};
};
