#include "ManualScheduler.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(ManualSchedulerLog, "Utilities.Timing.ManualScheduler")

ManualScheduler::ManualScheduler(QObject* parent, quint64 initialUs)
    : RuntimeScheduler(parent)
    , _nowUs(initialUs)
{
    qCDebug(ManualSchedulerLog) << this;
}

ManualScheduler::~ManualScheduler()
{
    qCDebug(ManualSchedulerLog) << this;
}

RuntimeScheduler::TaskId ManualScheduler::schedule(QObject* context, std::chrono::microseconds delay, Callback callback)
{
    if (!_canSchedule(context, delay, callback)) {
        return 0;
    }
    const auto delta = static_cast<quint64>((std::max) (delay, std::chrono::microseconds::zero()).count());
    if (delta > (std::numeric_limits<quint64>::max)() - _nowUs) {
        return 0;
    }
    const auto id = ++_nextTask;
    _tasks.emplace(std::make_pair(_nowUs + delta, id), Task{context, std::move(callback)});
    return id;
}

void ManualScheduler::cancel(TaskId task)
{
    if (!_isCurrentThread()) {
        return;
    }
    for (auto it = _tasks.begin(); it != _tasks.end(); ++it) {
        if (it->first.second == task) {
            _tasks.erase(it);
            return;
        }
    }
}

bool ManualScheduler::advanceToUs(quint64 targetUs)
{
    if (!_isCurrentThread() || _advancing || targetUs < _nowUs) {
        return false;
    }
    _advancing = true;
    const QPointer<ManualScheduler> guard(this);
    int dispatched = 0;
    while (!_tasks.empty() && _tasks.begin()->first.first <= targetUs) {
        if (++dispatched > 100000) {
            _advancing = false;
            return false;
        }
        auto node = _tasks.extract(_tasks.begin());
        _nowUs = node.key().first;
        auto task = std::move(node.mapped());
        if (task.context) {
            task.callback();
        }
        if (!guard) {
            return false;
        }
    }
    _nowUs = targetUs;
    _advancing = false;
    return true;
}

bool ManualScheduler::advanceBy(std::chrono::microseconds duration)
{
    return _isCurrentThread() && duration.count() >= 0 && static_cast<quint64>(duration.count()) <= (std::numeric_limits<quint64>::max)() - _nowUs &&
        advanceToUs(_nowUs + static_cast<quint64>(duration.count()));
}

bool ManualScheduler::advanceToNext(std::chrono::microseconds maxDelay, const QMetaObject& contextType)
{
    if (!_isCurrentThread() || _advancing || maxDelay.count() < 0) {
        return false;
    }
    const auto next = std::ranges::find_if(_tasks, [&contextType](const auto& entry) { return contextType.cast(entry.second.context.data()); });
    if (next == _tasks.end()) {
        return false;
    }
    const quint64 deadline = next->first.first;
    return deadline - _nowUs <= static_cast<quint64>(maxDelay.count()) && advanceToUs(deadline);
}

qsizetype ManualScheduler::pendingCount() const
{
    return std::count_if(_tasks.cbegin(), _tasks.cend(), [](const auto& task) { return !task.second.context.isNull(); });
}
