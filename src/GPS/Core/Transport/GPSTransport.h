#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>

#include <QtCore/QByteArrayView>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QString>

#include "GPSCancellation.h"

enum class GPSOpenStatus
{
    Opened,
    TimedOut,
    Cancelled,
    Error,
    Unsupported,
    PermissionDenied
};

enum class GPSReadStatus
{
    Data,
    TimedOut,
    Cancelled,
    Closed,
    Error,
    Overflow
};

enum class GPSWriteStatus
{
    Completed,
    TimedOut,
    Cancelled,
    Error,
    Unsupported
};

struct [[nodiscard]] GPSOpenResult
{
    GPSOpenStatus status = GPSOpenStatus::Unsupported;
    QString detail = {};
};

struct [[nodiscard]] GPSReadResult
{
    GPSReadStatus status = GPSReadStatus::TimedOut;
    int bytesRead = 0;
    QString detail = {};
    /// Monotonic receipt in the driver's clock domain. Absent for transports with no buffering clock.
    std::optional<uint64_t> receivedAtUs{};
    /// The bytes start a new stream after a sender change or loss of buffered input.
    bool discontinuity = false;
};

struct [[nodiscard]] GPSWriteResult
{
    GPSWriteStatus status = GPSWriteStatus::Unsupported;
    int acceptedBytes = 0;
    int writtenBytes = 0;
    QString detail = {};

    /// Invalid counts return -1 rather than masking inconsistent evidence.
    [[nodiscard]] int uncertainBytes() const { return acceptedBytes >= 0 && writtenBytes >= 0 && writtenBytes <= acceptedBytes ? acceptedBytes - writtenBytes : -1; }
};

/// Byte link the GPS driver reads and writes through.
/// Implemented by the owner of the physical connection and consumed by GPSDriver,
/// keeping the native protocol drivers decoupled from the concrete transport.
/// Construct, use, and destroy on one owner thread. Some blocking waits dispatch events.
/// Callbacks must not reenter, reopen, or destroy the transport during a call.
/// Other threads cancel through the GPSCancelSource that issued the construction token.
class GPSTransport
{
public:
    explicit GPSTransport(GPSCancelToken cancelToken);
    virtual ~GPSTransport();

    virtual GPSOpenResult open() = 0;
    virtual bool fatalError() const = 0;

    bool isCancelled() const { return _cancelToken.isCancelled(); }

    const GPSCancelToken& cancelToken() const { return _cancelToken; }

    /// Nonzero when the link cannot follow baud-rate changes (for example, a serial bridge).
    virtual unsigned fixedBaudrate() const { return 0; }

    /// Line rate reported by TCP, UDP and Bluetooth transports. Drivers may program the receiver's serial port
    /// at this rate (UBX CFG-PRT sets UART1), so a configured base's serial bridge must already use it.
    static constexpr unsigned BRIDGE_BAUDRATE = 115200;
    /// Received bytes a link buffers before it stops taking more (TCP), retires the session (serial or relayed) or drops the
    /// oldest (UDP).
    static constexpr qint64 READ_BUFFER_BYTES = qint64{64} * 1024;
    /// Bytes a link queues for writing at once.
    static constexpr qint64 WRITE_BUFFER_BYTES = qint64{4} * 1024;
    /// Bytes of corrections a link holds for a receiver, about two epochs of full observations.
    static constexpr qint64 CORRECTION_BUFFER_BYTES = qint64{8} * 1024;

    /// A nonpositive timeout polls immediately available input. Failures never carry usable stream bytes. An empty
    /// @a buffer reports the failure of a failed link without reading.
    virtual GPSReadResult read(std::span<uint8_t> buffer, std::chrono::milliseconds timeout) = 0;

    virtual std::chrono::milliseconds configurationWriteTimeout() const;

    /// Receiver configuration write under the command deadline, capped by configurationWriteTimeout().
    /// Counts describe transport progress, never receiver acknowledgement.
    /// A failed operation that accepted bytes retires the connection; open a new session before writing again.
    GPSWriteResult write(QByteArrayView bytes, QDeadlineTimer deadline);

    /// Queues @a bytes without waiting. The link checks @a deadline before handing the frame to its socket or port.
    /// Refuses the whole frame if the link cannot send or would hold more than CORRECTION_BUFFER_BYTES. Unlike
    /// the other operations, an event dispatched by a wait may call it. Not for a link that also gets configuration writes.
    [[nodiscard]] virtual bool queueCorrection(QByteArrayView, QDeadlineTimer) { return false; }

    /// @a handler runs on the owner thread for each queued correction that expired before its link could send it.
    void setCorrectionExpiredHandler(std::function<void()> handler) { _correctionExpired = std::move(handler); }

    /// Sets the link baud rate. Returns true on success. By default only a healthy link's fixed rate succeeds, as a
    /// network bridge cannot change it. A refused rate leaves the link usable unless fatalError() reports otherwise.
    virtual bool setBaudrate(unsigned baudrate);

    /// Discard bytes buffered at an earlier rate before listening for a receiver.
    /// Transports without a serial input queue have nothing to discard.
    virtual bool discardInput() { return true; }

protected:
    /// Real links must not start an expired write. A transport on a virtual clock can use its own time base.
    virtual GPSWriteResult writeExpired(QByteArrayView) { return {GPSWriteStatus::TimedOut}; }

    /// Receives non-empty bytes and an unexpired, capped deadline that implementations must honor.
    virtual GPSWriteResult writeData(QByteArrayView bytes, QDeadlineTimer deadline) = 0;

    void correctionExpired() const
    {
        if (_correctionExpired) {
            _correctionExpired();
        }
    }

private:
    std::function<void()> _correctionExpired;
    GPSCancelToken _cancelToken;
};
