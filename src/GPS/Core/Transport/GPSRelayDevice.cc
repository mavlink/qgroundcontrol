#include "GPSRelayDevice.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QMutexLocker>

bool GPSRelayInput::append(QByteArrayView bytes, quint64 receivedAtUs)
{
    const QMutexLocker lock(&_mutex);
    if (_closed || _overflowed || bytes.isEmpty()) {
        return false;
    }
    if (_bytes.size() + bytes.size() > GPSTransport::READ_BUFFER_BYTES) {
        _overflowed = true;
        return true;
    }
    const bool first = _bytes.isEmpty();
    _bytes.append(bytes);
    _receipts.record(_bytes.size(), receivedAtUs);
    return first;
}

qint64 GPSRelayInput::take(char* data, qint64 maxSize, quint64& receivedAtUs)
{
    const QMutexLocker lock(&_mutex);
    const qint64 count = _receipts.readSize((std::min) (maxSize, qint64(_bytes.size())));
    receivedAtUs = _receipts.consume(count);
    std::memcpy(data, _bytes.constData(), static_cast<size_t>(count));
    _bytes.remove(0, count);
    return count;
}

void GPSRelayInput::close()
{
    const QMutexLocker lock(&_mutex);
    _closed = true;
    _bytes.clear();
    _receipts.clear();
}

qint64 GPSRelayInput::size() const
{
    const QMutexLocker lock(&_mutex);
    return _overflowed ? 0 : _bytes.size();
}

bool GPSRelayInput::overflowed() const
{
    const QMutexLocker lock(&_mutex);
    return _overflowed;
}

GPSRelayDevice::~GPSRelayDevice()
{
    GPSRelayDevice::close();
}

bool GPSRelayDevice::waitForReadyRead(int msecs)
{
    Q_UNUSED(msecs)
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
    return _input->size() > 0;
}

void GPSRelayDevice::close()
{
    QIODevice::close();
    if (std::exchange(_closeRequested, true)) {
        return;
    }
    _input->close();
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
        // Input is stored at once, so it can get here before the link's report that it is open.
        linkReceived();
    }
}

void GPSRelayDevice::linkReceived()
{
    if (_state != State::Open) {
        return;
    }
    if (overflowed()) {
        linkClosed(QStringLiteral("GPS input buffer exhausted; reconnect required to restore stream continuity"), GPSOpenStatus::Error);
    } else if (_input->size() > 0) {
        emit readyRead();
    }
}

void GPSRelayDevice::linkWrote(qint64 bytes)
{
    const qint64 confirmed = std::clamp(bytes, qint64(0), _unconfirmed);
    if (_state == State::Open && confirmed > 0) {
        _unconfirmed -= confirmed;
        emit bytesWritten(confirmed);
    }
}

void GPSRelayDevice::linkWriteExpired(qint64 bytes)
{
    const qint64 expired = std::clamp(bytes, qint64(0), _unconfirmed);
    if (expired > 0) {
        _unconfirmed -= expired;
        emit writeExpired();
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
    return _input->take(data, maxSize, _lastReadUs);
}

qint64 GPSRelayDevice::writeData(const char* data, qint64 maxSize)
{
    if (_state != State::Open) {
        return -1;
    }
    // Counted first: a link on this thread can confirm the bytes at once.
    _unconfirmed += maxSize;
    emit writeRequested(QByteArray(data, maxSize), _writeDeadline);
    return maxSize;
}

void GPSRelayDevice::_setState(State state)
{
    if (std::exchange(_state, state) != state) {
        emit stateChanged();
    }
}
