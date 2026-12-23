#pragma once

#include <QtCore/QDeadlineTimer>
#include <QtCore/QMutex>
#include <QtCore/QWaitCondition>

// Clang's thread safety analysis: https://clang.llvm.org/docs/ThreadSafetyAnalysis.html
#if defined(__clang__)
#define QGC_THREAD_ANNOTATION(attribute) __attribute__((attribute))
#else
#define QGC_THREAD_ANNOTATION(attribute)
#endif

/// The member may only be used while @a mutex is locked.
#define QGC_GUARDED_BY(mutex) QGC_THREAD_ANNOTATION(guarded_by(mutex))
/// The function may only be called while the mutex is locked.
#define QGC_REQUIRES(...) QGC_THREAD_ANNOTATION(requires_capability(__VA_ARGS__))

/// A QMutex whose use Clang builds check: using a QGC_GUARDED_BY member or calling a QGC_REQUIRES function without the
/// lock is a warning, which CI makes an error. Qt's own QMutex and QMutexLocker have no annotations to check.
class QGC_THREAD_ANNOTATION(capability("mutex")) QGCMutex
{
public:
    void lock() QGC_THREAD_ANNOTATION(acquire_capability()) { _mutex.lock(); }
    void unlock() QGC_THREAD_ANNOTATION(release_capability()) { _mutex.unlock(); }

    /// Unlocks while waiting for @a condition and locks again; returns false when @a deadline passed first.
    bool wait(QWaitCondition& condition, QDeadlineTimer deadline = QDeadlineTimer(QDeadlineTimer::Forever)) QGC_REQUIRES(this) { return condition.wait(&_mutex, deadline); }

private:
    QMutex _mutex;
};

/// Locks a QGCMutex for its scope, as QMutexLocker does a QMutex.
class QGC_THREAD_ANNOTATION(scoped_lockable) QGCMutexLocker
{
public:
    explicit QGCMutexLocker(QGCMutex& mutex) QGC_THREAD_ANNOTATION(acquire_capability(mutex))
        : _mutex(mutex)
    {
        _mutex.lock();
    }

    ~QGCMutexLocker() QGC_THREAD_ANNOTATION(release_capability())
    {
        if (_locked) {
            _mutex.unlock();
        }
    }

    void unlock() QGC_THREAD_ANNOTATION(release_capability())
    {
        _mutex.unlock();
        _locked = false;
    }

    void relock() QGC_THREAD_ANNOTATION(acquire_capability())
    {
        _mutex.lock();
        _locked = true;
    }

private:
    Q_DISABLE_COPY_MOVE(QGCMutexLocker)

    QGCMutex& _mutex;
    bool _locked = true;
};
