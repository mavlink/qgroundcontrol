#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include <QtCore/QFutureWatcher>
#include <QtCore/QObject>

template <typename T>
class QPromise;
class QThreadPool;

/// \brief Runs one piece of work on a worker thread, and hands its result to a callback
///
/// A job is started by start() and is running when that returns. It is a child of the context given to it, deletes
/// itself once it has ended, and calls its callback once, on the thread of the context. cancel() on the job, deleting
/// it and deleting the context all end it the same way: the callback is not called. A caller that has moved on needs
/// no check in the callback.
///
/// @code
/// _job = BackgroundJob::start(
///     this, QThreadPool::globalInstance(), [path](BackgroundJob::Control& control) { return parse(path, control); },
///     [this](const ParseResult& result) { ... });
/// connect(_job, &BackgroundJob::progressChanged, this, &MyClass::_showProgress);
/// // Later, if the result is no longer wanted. _job is a QPointer: the job deletes itself
/// if (_job) {
///     _job->cancel();
/// }
/// @endcode
class BackgroundJob : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BackgroundJob)

public:
    /// The job as its work sees it, on the worker thread
    class Control
    {
    public:
        explicit Control(QPromise<void>& promise);

        /// Whether the job was cancelled. Work that takes long asks this regularly, and returns early if so: the
        /// result is then dropped
        bool isCancelled() const;

        /// Report the progress, from 0.0 to 1.0. The job passes it on in steps of a hundredth
        void setProgress(qreal progress);

    private:
        QPromise<void>& _promise;
        int _percent = 0;
    };

    /// Cancels the job and waits for its worker, which stops when the work next asks Control::isCancelled(). Work that
    /// has not started yet never runs
    ~BackgroundJob() override;

    /// Run work on a thread of a pool
    /// @param work Called with a Control& on the worker thread, and returns the result. It must not throw. It must not
    ///        use the context or anything else of the caller's thread: capture copies
    /// @param done Called with the result
    /// @return The job, already running. Hold it in a QPointer to cancel it
    template <typename Work, typename Done>
    static BackgroundJob* start(QObject* context, QThreadPool* pool, Work work, Done done)
    {
        using Result = std::invoke_result_t<const Work&, Control&>;
        // Written by the worker, and read once it has finished
        const auto result = std::make_shared<std::optional<Result>>();
        auto* const job = new BackgroundJob(context, [result, done = std::move(done)]() { done(std::as_const(*result).value()); });
        job->_run(pool, [result, work = std::move(work)](Control& control) { result->emplace(work(control)); });
        return job;
    }

    /// Progress of the work, from 0.0 to 1.0
    qreal progress() const { return _progress; }

    /// End the job without calling back
    /// The job deletes itself once its worker has stopped.
    void cancel();

signals:
    void progressChanged(qreal progress);

private slots:
    void _onProgressValueChanged(int percent);
    void _onFinished();

private:
    BackgroundJob(QObject* context, std::function<void()> done);

    void _run(QThreadPool* pool, std::function<void(Control&)> work);

    QFutureWatcher<void> _watcher;
    std::function<void()> _done;
    qreal _progress = 0.0;
};
