// Shows ThreadSanitizer the locks GStreamer takes. A GMutex is a futex inside GLib, which isn't built with TSan, so data
// that a pad's, a bus's or a queue's lock hands to another thread would look unsynchronized. These definitions in the
// executable come before GLib's for every library that calls them. GLib's own calls don't get here.

#include <dlfcn.h>
#include <sanitizer/tsan_interface.h>

#include <glib.h>

namespace {

/// GLib's definition of @p function, which the one in this file hides.
template <typename Function>
Function* glibFunction(Function* /*function*/, const char* name)
{
    return reinterpret_cast<Function*>(dlsym(RTLD_NEXT, name));
}

}  // namespace

void g_mutex_lock(GMutex* mutex)
{
    static auto* const lock = glibFunction(&g_mutex_lock, "g_mutex_lock");
    lock(mutex);
    __tsan_acquire(mutex);
}

gboolean g_mutex_trylock(GMutex* mutex)
{
    static auto* const trylock = glibFunction(&g_mutex_trylock, "g_mutex_trylock");
    const gboolean locked = trylock(mutex);
    if (locked) {
        __tsan_acquire(mutex);
    }
    return locked;
}

void g_mutex_unlock(GMutex* mutex)
{
    static auto* const unlock = glibFunction(&g_mutex_unlock, "g_mutex_unlock");
    __tsan_release(mutex);
    unlock(mutex);
}

// Waiting unlocks the mutex and locks it again inside GLib.
void g_cond_wait(GCond* cond, GMutex* mutex)
{
    static auto* const wait = glibFunction(&g_cond_wait, "g_cond_wait");
    __tsan_release(mutex);
    wait(cond, mutex);
    __tsan_acquire(mutex);
}

gboolean g_cond_wait_until(GCond* cond, GMutex* mutex, gint64 endTime)
{
    static auto* const waitUntil = glibFunction(&g_cond_wait_until, "g_cond_wait_until");
    __tsan_release(mutex);
    const gboolean signalled = waitUntil(cond, mutex, endTime);
    __tsan_acquire(mutex);
    return signalled;
}
