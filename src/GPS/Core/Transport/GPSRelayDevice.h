#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QIODevice>
#include <QtCore/QString>

#include "GPSTransport.h"

/// A receiver link that an object on another thread serves, as the session's own device. The two sides only exchange
/// signals: the link's object connects to the ones here and to the link*() slots, both before the session starts.
/// Closed or destroyed, the device ends the session's side.
class GPSRelayDevice final : public QIODevice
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

    /// The session left more than GPSTransport::READ_BUFFER_BYTES of input unread, which ended the link.
    bool overflowed() const { return _overflowed; }

    bool isSequential() const override { return true; }

    qint64 bytesAvailable() const override { return _input.size() + QIODevice::bytesAvailable(); }

    /// Bytes the link has not confirmed with linkWrote().
    qint64 bytesToWrite() const override { return _unconfirmed; }

    /// Takes in what the link reported, without waiting for more.
    bool waitForReadyRead(int msecs) override;
    void close() override;

public slots:
    void linkConnecting();
    void linkOpened();
    void linkReceived(const QByteArray& bytes);
    void linkWrote(qint64 bytes);
    /// The link was lost or could not be opened. Input it reported before can still be read.
    void linkClosed(const QString& reason, GPSOpenStatus openFailure);

signals:
    /// For the link: bring it up, send @a bytes, and take it down, the last once and even if it was never brought up.
    void openRequested();
    void writeRequested(const QByteArray& bytes);
    void closeRequested();
    /// For the session.
    void stateChanged();

protected:
    qint64 readData(char* data, qint64 maxSize) override;
    qint64 writeData(const char* data, qint64 maxSize) override;

private:
    void _setState(State state);

    State _state = State::Waiting;
    QByteArray _input;
    qint64 _unconfirmed = 0;
    QString _endReason;
    GPSOpenStatus _openFailure = GPSOpenStatus::Error;
    bool _overflowed = false;
    bool _closeRequested = false;
};
