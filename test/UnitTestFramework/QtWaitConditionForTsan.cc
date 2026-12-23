// Shows ThreadSanitizer that a waiting thread gives up its mutex. TSan sees QGC's code lock a QMutex, through Qt's
// annotated header, but not the Qt library unlock and relock it inside QWaitCondition::wait(), so data the mutex guards
// would look unsynchronized. The linker's --wrap option sends QGC's calls here and leaves alone the Qt libraries' own,
// whose mutexes TSan never sees locked.

#include <sanitizer/tsan_interface.h>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QMutex>
#include <QtCore/QWaitCondition>

namespace {

template <typename Wait>
bool waitUnlocked(QMutex* mutex, Wait wait)
{
    __tsan_mutex_pre_unlock(mutex, 0);
    __tsan_mutex_post_unlock(mutex, 0);
    const bool woken = wait();
    __tsan_mutex_pre_lock(mutex, 0);
    __tsan_mutex_post_lock(mutex, 0, 0);
    return woken;
}

}  // namespace

extern "C" {

bool __real__ZN14QWaitCondition4waitEP6QMutex14QDeadlineTimer(QWaitCondition* condition, QMutex* mutex, QDeadlineTimer deadline);
bool __real__ZN14QWaitCondition4waitEP6QMutexm(QWaitCondition* condition, QMutex* mutex, unsigned long time);

bool __wrap__ZN14QWaitCondition4waitEP6QMutex14QDeadlineTimer(QWaitCondition* condition, QMutex* mutex, QDeadlineTimer deadline)
{
    return waitUnlocked(mutex, [&] { return __real__ZN14QWaitCondition4waitEP6QMutex14QDeadlineTimer(condition, mutex, deadline); });
}

bool __wrap__ZN14QWaitCondition4waitEP6QMutexm(QWaitCondition* condition, QMutex* mutex, unsigned long time)
{
    return waitUnlocked(mutex, [&] { return __real__ZN14QWaitCondition4waitEP6QMutexm(condition, mutex, time); });
}

}  // extern "C"
