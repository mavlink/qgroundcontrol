#include "BackgroundJob.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QPromise>
#include <QtCore/QThreadPool>

BackgroundJob::Control::Control(QPromise<void>& promise)
    : _promise(promise)
{}

bool BackgroundJob::Control::isCancelled() const
{
    return _promise.isCanceled();
}

void BackgroundJob::Control::setProgress(qreal progress)
{
    // Setting a value takes a lock, and work may report far more often than the value changes
    const int percent = static_cast<int>(progress * 100.0);
    if (percent != _percent) {
        _percent = percent;
        _promise.setProgressValue(percent);
    }
}

BackgroundJob::BackgroundJob(QObject* context, std::function<void()> done)
    : QObject(context)
    , _done(std::move(done))
{
    // Connected before the future is set, as Qt asks
    connect(&_watcher, &QFutureWatcher<void>::progressValueChanged, this, &BackgroundJob::_onProgressValueChanged);
    connect(&_watcher, &QFutureWatcher<void>::finished, this, &BackgroundJob::_onFinished);
}

BackgroundJob::~BackgroundJob()
{
    _watcher.cancel();
    _watcher.waitForFinished();
}

void BackgroundJob::cancel()
{
    _watcher.cancel();
}

void BackgroundJob::_onProgressValueChanged(int percent)
{
    const qreal progress = static_cast<qreal>(percent) / 100.0;
    if (!qFuzzyCompare(_progress, progress)) {
        _progress = progress;
        emit progressChanged(_progress);
    }
}

void BackgroundJob::_onFinished()
{
    deleteLater();
    // Also if cancel() came too late to stop the work. Work that never started has no result
    if (_watcher.isCanceled()) {
        return;
    }
    // Taken out first: the callback may delete the job through its context
    const std::function<void()> done = std::exchange(_done, nullptr);
    done();
}

void BackgroundJob::_run(QThreadPool* pool, std::function<void(Control&)> work)
{
    // QtConcurrent passes in the promise of the returned future
    _watcher.setFuture(QtConcurrent::run(pool, [work = std::move(work)](QPromise<void>& promise) {
        promise.setProgressRange(0, 100);
        Control control(promise);
        work(control);
    }));
}
