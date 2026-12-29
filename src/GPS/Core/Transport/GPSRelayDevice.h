#pragma once

#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QIODevice>
#include <QtCore/QMutex>
#include <QtCore/QString>

#include "GPSTransport.h"
#include "ReadTimestamp.h"

/// What a link received and its session has yet to read, at most GPSTransport::READ_BUFFER_BYTES. The link stores it
/// here at once instead of sending it with an event, as events pile up without limit while the session's thread stalls.
/// Safe to use from any thread.
class GPSRelayInput
{
public:
    /// Input that does not fit ends the stream, as a decoder must not read on past a gap.
    /// @return whether to call GPSRelayDevice::linkReceived(), which one call does for all input until the next read.
    [[nodiscard]] bool append(QByteArrayView bytes, quint64 receivedAtUs = ReadTimestamp::nowUs());
    /// Takes up to @a maxSize bytes. @return how many.
    qint64 take(char* data, qint64 maxSize, quint64& receivedAtUs);
    /// Drops the input, and all that is still to come.
    void close();

    /// Zero once the input overflowed.
    qint64 size() const;
    bool overflowed() const;

private:
    mutable QMutex _mutex;
    QByteArray _bytes;
    ReadTimestampQueue _receipts;
    bool _overflowed = false;
    bool _closed = false;
};

/// A receiver link that an object on another thread serves, as the session's own device. The two sides exchange signals
/// and the input(): the link's object connects to the ones here and to the link*() slots, both before the session
/// starts. Closed or destroyed, the device ends the session's side.
class GPSRelayDevice final : public QIODevice, public ReadTimestamp
{
    Q_OBJECT

public:
    enum class State
    {
        /// The link has yet to start connecting, as while the user answers a permission request.
        Waiting,
        Connecting,
        Open,
        Ended,
    };

    GPSRelayDevice() = default;
    ~GPSRelayDevice() override;

    State state() const { return _state; }

    /// Why the link ended, for the user; can be empty.
    const QString& endReason() const { return _endReason; }

    /// How opening the link fails once it has ended.
    GPSOpenStatus openFailure() const { return _openFailure; }

    /// The session left more input unread than input() holds, which ended the link.
    bool overflowed() const { return _input->overflowed(); }

    /// Where the link stores what it receives, also while this device is gone.
    const std::shared_ptr<GPSRelayInput>& input() const { return _input; }

    /// When the session gives up on what it writes from now on.
    void setWriteDeadline(QDeadlineTimer deadline) { _writeDeadline = deadline; }

    bool isSequential() const override { return true; }
    quint64 lastReadTimestampUs() const override { return _lastReadUs; }

    qint64 bytesAvailable() const override { return _input->size() + QIODevice::bytesAvailable(); }

    /// Bytes the link has not confirmed with linkWrote().
    qint64 bytesToWrite() const override { return _unconfirmed; }

    /// Takes in what the link reported, without waiting for more.
    bool waitForReadyRead(int msecs) override;
    void close() override;

public slots:
    void linkConnecting();
    void linkOpened();
    /// The link stored input.
    void linkReceived();
    void linkWrote(qint64 bytes);
    /// Release the backlog without confirming a write that never reached the socket.
    void linkWriteExpired(qint64 bytes);
    /// The link was lost or could not be opened. Input it reported before can still be read.
    void linkClosed(const QString& reason, GPSOpenStatus openFailure);

signals:
    /// For the link: bring it up, send @a bytes, and take it down, the last once and even if it was never brought up.
    /// The link can get to a request late. It must not connect or send once @a session is cancelled, nor send after
    /// @a deadline, when the session has already reported that the bytes were not sent.
    void openRequested(const GPSCancelToken& session);
    void writeRequested(const QByteArray& bytes, const QDeadlineTimer& deadline);
    void closeRequested();
    /// For the session.
    void stateChanged();
    /// The link gave up on a write whose deadline had passed.
    void writeExpired();

protected:
    qint64 readData(char* data, qint64 maxSize) override;
    qint64 writeData(const char* data, qint64 maxSize) override;

private:
    void _setState(State state);

    State _state = State::Waiting;
    const std::shared_ptr<GPSRelayInput> _input = std::make_shared<GPSRelayInput>();
    QDeadlineTimer _writeDeadline{QDeadlineTimer::Forever};
    qint64 _unconfirmed = 0;
    quint64 _lastReadUs = 0;
    QString _endReason;
    GPSOpenStatus _openFailure = GPSOpenStatus::Error;
    bool _closeRequested = false;
};
