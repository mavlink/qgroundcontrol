#include "StreamSupervisor.h"

#include <algorithm>

StreamSupervisor::StreamSupervisor(QObject* parent, ExponentialBackoff backoff, RuntimeScheduler* scheduler)
    : QObject(parent)
    , _backoff(backoff)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _reconnectTask(_scheduler, this)
{}

VideoReceiver::State StreamSupervisor::state() const
{
    switch (_phase) {
    case Phase::Connecting:
        return VideoReceiver::State::Connecting;
    case Phase::Streaming:
        return VideoReceiver::State::Streaming;
    case Phase::Reconnecting:
        return VideoReceiver::State::Reconnecting;
    case Phase::Idle:
    case Phase::Halted:
        break;
    }
    return VideoReceiver::State::Stopped;
}

int StreamSupervisor::reconnects() const
{
    return std::max(0, _streamedSessions - 1);
}

std::chrono::milliseconds StreamSupervisor::uptime() const
{
    const auto elapsed = std::chrono::microseconds(_streamingSinceUs ? _scheduler->nowUs() - *_streamingSinceUs : 0);
    return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
}

void StreamSupervisor::startOver()
{
    _reconnectTask.cancel();
    _backoff.reset();
    _streamedSessions = 0;
    _haltedPermanently = false;
    if (_phase == Phase::Halted) {
        _setPhase(Phase::Idle);
    }
}

void StreamSupervisor::stop()
{
    _reconnectTask.cancel();
    _streamingSinceUs.reset();
    _haltedPermanently = false;
    _setPhase(Phase::Idle);
}

void StreamSupervisor::sessionStarted()
{
    _reconnectTask.cancel();
    _streamingSinceUs.reset();
    _setPhase(Phase::Connecting);
}

void StreamSupervisor::sessionStreaming()
{
    if (!_streamingSinceUs) {
        ++_streamedSessions;
        _streamingSinceUs = _scheduler->nowUs();
    }
    _setPhase(Phase::Streaming);
}

StreamSupervisor::FailureOutcome StreamSupervisor::sessionFailed(const QString& message, Failure failure, bool autoReconnect)
{
    const bool permanent = (failure == Failure::Permanent);
    _lastFailure = message;
    if (_streamingSinceUs) {
        _backoff.reset();
        _streamingSinceUs.reset();
    }

    if (permanent || !autoReconnect) {
        _reconnectTask.cancel();
        _haltedPermanently = permanent;
        _setPhase(Phase::Halted);
        return {.halted = true};
    }

    const std::chrono::milliseconds delay = _backoff.next();
    _reconnectTask.schedule(delay, [this] { emit reconnectDue(); });
    _setPhase(Phase::Reconnecting);
    return {.halted = false, .reconnectDelay = delay};
}

StreamSupervisor::AutoReconnectChange StreamSupervisor::autoReconnectChanged(bool autoReconnect)
{
    if (!autoReconnect && reconnectPending()) {
        _reconnectTask.cancel();
        _haltedPermanently = false;
        _setPhase(Phase::Halted);
        return AutoReconnectChange::Halted;
    }
    if (autoReconnect && (_phase == Phase::Halted) && !_haltedPermanently) {
        _setPhase(Phase::Idle);
        return AutoReconnectChange::Resumable;
    }
    return AutoReconnectChange::None;
}

void StreamSupervisor::reconnectNow()
{
    if (!reconnectPending()) {
        return;
    }
    _reconnectTask.cancel();
    _backoff.reset();
    emit reconnectDue();
}

void StreamSupervisor::_setPhase(Phase phase)
{
    if (phase == _phase) {
        return;
    }
    const VideoReceiver::State previous = state();
    _phase = phase;
    if (state() != previous) {
        emit stateChanged(state());
    }
}
