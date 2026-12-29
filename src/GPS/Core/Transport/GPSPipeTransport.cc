#include "GPSPipeTransport.h"

#include <algorithm>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSPipeTransportLog, "GPS.Transport.GPSPipeTransport")

namespace {

/// How long a queued call may wait for a read that has no input.
constexpr std::chrono::milliseconds QUEUED_CALL_INTERVAL{50};

}  // namespace

GPSPipeTransport::GPSPipeTransport(std::shared_ptr<GPSPipe> pipe, GPSCancelToken cancelToken, Timeouts timeouts, GPSClock clock)
    : GPSTransport(std::move(cancelToken))
    , _pipe(std::move(pipe))
    , _timeouts(timeouts)
    , _clock(std::move(clock))
    , _wakeOnCancel(this->cancelToken(), [session = _pipe]() { session->_wakeSession(); })
{}

GPSPipeTransport::GPSPipeTransport(std::shared_ptr<GPSPipe> pipe, GPSCancelToken cancelToken)
    : GPSPipeTransport(std::move(pipe), std::move(cancelToken), Timeouts{})
{}

GPSPipeTransport::~GPSPipeTransport()
{
    _pipe->_closeSession();
}

std::function<std::unique_ptr<GPSTransport>(GPSCancelToken)> GPSPipeTransport::factory(std::shared_ptr<GPSPipe> pipe, Timeouts timeouts)
{
    // Counts the factory's copies and its transport apart from the pipe's other owners.
    GPSPipe* const session = pipe.get();
    const std::shared_ptr<GPSPipe> sessionSide(session, [pipe = std::move(pipe)](GPSPipe* ended) { ended->_closeSession(); });
    return [sessionSide, timeouts](GPSCancelToken cancelToken) -> std::unique_ptr<GPSTransport> {
        return std::make_unique<GPSPipeTransport>(sessionSide, std::move(cancelToken), timeouts);
    };
}

GPSOpenResult GPSPipeTransport::open()
{
    GPSOpenResult result = _pipe->_open({cancelToken(), _clock}, _timeouts.open);
    if (result.status != GPSOpenStatus::Opened) {
        qCDebug(GPSPipeTransportLog) << "The receiver's link did not open:" << result.detail;
        // The link's owner stops bringing up a link nothing waits for.
        _pipe->_closeSession();
    }
    return result;
}

bool GPSPipeTransport::fatalError() const
{
    return _pipe->_fatal();
}

GPSReadResult GPSPipeTransport::read(std::span<uint8_t> buffer, std::chrono::milliseconds timeout)
{
    const uint64_t startedUs = _clock.nowUs();
    auto remaining = timeout;
    while (true) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        GPSReadResult result = _pipe->_read({cancelToken(), _clock}, buffer, (std::min) (remaining, QUEUED_CALL_INTERVAL));
        remaining = timeout - std::chrono::floor<std::chrono::milliseconds>(std::chrono::microseconds(_clock.nowUs() - startedUs));
        if (result.status != GPSReadStatus::TimedOut || remaining <= std::chrono::milliseconds::zero()) {
            return result;
        }
    }
}

bool GPSPipeTransport::queueCorrection(QByteArrayView bytes)
{
    return !isCancelled() && _pipe->_queue(bytes);
}

GPSWriteResult GPSPipeTransport::writeData(QByteArrayView bytes, QDeadlineTimer deadline)
{
    return _pipe->_write({cancelToken(), _clock}, bytes, deadline);
}
