#include "GPSRelayTransport.h"

#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QThread>

#include "GPSRelayDevice.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSRelayTransportLog, "GPS.Transport.GPSRelayTransport")

GPSRelayTransport::GPSRelayTransport(std::shared_ptr<GPSRelayDevice> device, GPSCancelToken cancelToken, std::chrono::milliseconds openTimeout)
    : GPSDeviceTransport(std::move(cancelToken))
    , _device(std::move(device))
    , _openTimeout(openTimeout)
{
    (void) _device->moveToThread(QThread::currentThread());
    (void) QObject::connect(_device.get(), &GPSRelayDevice::writeExpired, &_context, [this]() { correctionExpired(); });
}

GPSRelayTransport::~GPSRelayTransport()
{
    _device->close();
}

std::function<std::unique_ptr<GPSTransport>(GPSCancelToken)> GPSRelayTransport::factory(std::shared_ptr<GPSRelayDevice> device, std::chrono::milliseconds openTimeout)
{
    (void) device->moveToThread(nullptr);
    return [device = std::move(device), openTimeout](GPSCancelToken cancelToken) -> std::unique_ptr<GPSTransport> {
        return std::make_unique<GPSRelayTransport>(device, std::move(cancelToken), openTimeout);
    };
}

GPSOpenResult GPSRelayTransport::open()
{
    using State = GPSRelayDevice::State;
    if (isCancelled()) {
        return {GPSOpenStatus::Cancelled};
    }
    if (_device->state() == State::Waiting) {
        emit _device->openRequested(cancelToken());
    }
    // The user may take any time to answer a permission request, so only the connection itself is timed.
    (void) waitUntil([this]() { return _device->state() != State::Waiting; }, QDeadlineTimer(QDeadlineTimer::Forever));
    (void) waitUntil([this]() { return _device->state() != State::Connecting; }, QDeadlineTimer(_openTimeout));
    if (_device->state() == State::Open && !isCancelled()) {
        return {GPSOpenStatus::Opened};
    }
    GPSOpenResult result{GPSOpenStatus::Cancelled};
    if (!isCancelled()) {
        result = _device->state() == State::Ended
            ? GPSOpenResult{_device->openFailure(), _device->endReason()}
            : GPSOpenResult{GPSOpenStatus::TimedOut, QCoreApplication::translate("GPSTransport", "Receiver connection timed out")};
        qCDebug(GPSRelayTransportLog) << "The receiver's link did not open:" << result.detail;
    }
    _device->close();
    return result;
}

bool GPSRelayTransport::fatalError() const
{
    return _device->state() != GPSRelayDevice::State::Open;
}

QIODevice* GPSRelayTransport::device() const
{
    return _device.get();
}

GPSReadResult GPSRelayTransport::readFailure() const
{
    return {_device->overflowed() ? GPSReadStatus::Overflow : GPSReadStatus::Closed, 0, _device->endReason()};
}

bool GPSRelayTransport::queueCorrection(QByteArrayView bytes, QDeadlineTimer deadline)
{
    _device->setWriteDeadline(deadline);
    return GPSDeviceTransport::queueCorrection(bytes, deadline);
}

GPSWriteResult GPSRelayTransport::writeData(QByteArrayView bytes, QDeadlineTimer deadline)
{
    _device->setWriteDeadline(deadline);
    return GPSDeviceTransport::writeData(bytes, deadline);
}
