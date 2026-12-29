#include "GPSRelayDevice.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>

GPSRelayDevice::~GPSRelayDevice()
{
    GPSRelayDevice::close();
}

bool GPSRelayDevice::waitForReadyRead(int msecs)
{
    Q_UNUSED(msecs)
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
    return !_input.isEmpty();
}

void GPSRelayDevice::close()
{
    QIODevice::close();
    if (std::exchange(_closeRequested, true)) {
        return;
    }
    _input.clear();
    _unconfirmed = 0;
    _setState(State::Ended);
    emit closeRequested();
}

void GPSRelayDevice::linkConnecting()
{
    if (_state == State::Waiting) {
        _setState(State::Connecting);
    }
}

void GPSRelayDevice::linkOpened()
{
    if (_state == State::Connecting && open(QIODevice::ReadWrite | QIODevice::Unbuffered)) {
        _setState(State::Open);
    }
}

void GPSRelayDevice::linkReceived(const QByteArray& bytes)
{
    if (_state != State::Open) {
        return;
    }
    if (_input.size() + bytes.size() > GPSTransport::READ_BUFFER_BYTES) {
        // End the link rather than decode a stream with a gap.
        _input.clear();
        _overflowed = true;
        linkClosed(QStringLiteral("GPS input buffer exhausted; reconnect required to restore stream continuity"), GPSOpenStatus::Error);
        return;
    }
    _input += bytes;
    emit readyRead();
}

void GPSRelayDevice::linkWrote(qint64 bytes)
{
    const qint64 confirmed = std::clamp(bytes, qint64(0), _unconfirmed);
    if (_state == State::Open && confirmed > 0) {
        _unconfirmed -= confirmed;
        emit bytesWritten(confirmed);
    }
}

void GPSRelayDevice::linkClosed(const QString& reason, GPSOpenStatus openFailure)
{
    if (_state != State::Ended) {
        _endReason = reason;
        _openFailure = openFailure;
        _setState(State::Ended);
    }
}

qint64 GPSRelayDevice::readData(char* data, qint64 maxSize)
{
    const qint64 count = (std::min) (maxSize, qint64(_input.size()));
    std::memcpy(data, _input.constData(), static_cast<size_t>(count));
    _input.remove(0, count);
    return count;
}

qint64 GPSRelayDevice::writeData(const char* data, qint64 maxSize)
{
    if (_state != State::Open) {
        return -1;
    }
    // Counted first: a link on this thread can confirm the bytes at once.
    _unconfirmed += maxSize;
    emit writeRequested(QByteArray(data, maxSize));
    return maxSize;
}

void GPSRelayDevice::_setState(State state)
{
    if (std::exchange(_state, state) != state) {
        emit stateChanged();
    }
}
