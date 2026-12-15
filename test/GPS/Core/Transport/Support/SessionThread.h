#pragma once

#include <functional>
#include <thread>
#include <utility>

#include <QtCore/QSemaphore>

#include "GPSCancellation.h"

namespace GPSTest {

/// Runs a session's body as a receiver worker runs its transport: on a thread of its own. Destruction stops the
/// session and joins the thread, so a check that fails leaves no thread waiting.
class SessionThread
{
public:
    SessionThread(GPSCancelSource stop, std::function<void()> body)
        : _stop(std::move(stop))
        , _thread([this, body = std::move(body)] {
            body();
            _finished.release();
        })
    {}

    ~SessionThread()
    {
        if (_thread.joinable()) {
            _stop.cancel();
            _thread.join();
        }
    }

    Q_DISABLE_COPY_MOVE(SessionThread)

    /// A zero timeout polls, so the owner can keep dispatching events between calls.
    [[nodiscard]] bool wait(int timeoutMs)
    {
        if (_thread.joinable()) {
            if (!_finished.tryAcquire(1, timeoutMs)) {
                return false;
            }
            _thread.join();
        }
        return true;
    }

private:
    GPSCancelSource _stop;
    QSemaphore _finished;
    std::thread _thread;
};

}  // namespace GPSTest
