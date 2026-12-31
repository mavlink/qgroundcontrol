#pragma once

#include <memory>

#include <QtCore/QPointer>

#include "RuntimeScheduler.h"

/// Owns one deferred callback on the scheduler's thread; replacing or destroying it cancels the callback.
/// All access, including destruction, must occur on that thread.
class ScheduledTask
{
public:
    ScheduledTask(RuntimeScheduler* scheduler, QObject* context);
    ~ScheduledTask();

    Q_DISABLE_COPY_MOVE(ScheduledTask)

    /// Cancel pending work on the previous scheduler before switching clocks.
    void setScheduler(RuntimeScheduler& scheduler);
    bool schedule(std::chrono::microseconds delay, RuntimeScheduler::Callback callback);
    /// Runs @a callback every @a interval until cancelled or replaced. Each run is rescheduled before the callback,
    /// so the callback may cancel or replace it.
    bool scheduleRepeating(std::chrono::microseconds interval, RuntimeScheduler::Callback callback);
    void cancel();
    bool active() const;

private:
    struct State
    {
        RuntimeScheduler::TaskId id = 0;
        quint64 generation = 0;
    };

    QPointer<RuntimeScheduler> _scheduler;
    QPointer<QObject> _context;
    std::shared_ptr<State> _state;
};
