#include "FatalStack.h"

#include <QtCore/QtGlobal>

#if __has_include(<execinfo.h>) && !defined(Q_OS_ANDROID)
#include <array>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <memory>
#include <pthread.h>

QString currentStack()
{
    std::array<void*, 40> addresses{};
    const int count = backtrace(addresses.data(), int(addresses.size()));
    const std::unique_ptr<char*, decltype(&std::free)> symbols(backtrace_symbols(addresses.data(), count), &std::free);
    QString stack;
    for (int i = 1; symbols && (i < count); ++i) {
        stack += QStringLiteral("    ") + QString::fromLocal8Bit(symbols.get()[i]).simplified() + QLatin1Char('\n');
    }
    return stack;
}
#else
QString currentStack()
{
    return {};
}
#endif

#ifdef Q_OS_WIN

#include <intrin.h>

#include <QtCore/qt_windows.h>

void printFatalStack()
{
    // Qt Test's crash handler, which prints the stack of the thread that calls it
    const LPTOP_LEVEL_EXCEPTION_FILTER crashHandler = SetUnhandledExceptionFilter(nullptr);
    if (!crashHandler) {
        return;
    }
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{};
    record.ExceptionCode = 0x40000015;  // STATUS_FATAL_APP_EXIT
    record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    record.ExceptionAddress = _ReturnAddress();
    EXCEPTION_POINTERS pointers{&record, &context};
    (void) crashHandler(&pointers);
}

#elif defined(Q_OS_MACOS)

#include <cstdio>
#include <cxxabi.h>
#include <dlfcn.h>
#include <mach/mach.h>

namespace {

using Addresses = std::array<vm_address_t, 48>;

/// The addresses @p thread, which is suspended, is at: its own, then those its calls return to. Allocates nothing, as
/// the thread may hold the lock for that.
std::size_t walkStack(thread_act_t thread, Addresses& addresses)
{
#ifdef Q_PROCESSOR_ARM
    arm_thread_state64_t state{};
    mach_msg_type_number_t size = ARM_THREAD_STATE64_COUNT;
    if (thread_get_state(thread, ARM_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state), &size) != KERN_SUCCESS) {
        return 0;
    }
    vm_address_t address = arm_thread_state64_get_pc(state);
    vm_address_t frame = arm_thread_state64_get_fp(state);
#else
    x86_thread_state64_t state{};
    mach_msg_type_number_t size = x86_THREAD_STATE64_COUNT;
    if (thread_get_state(thread, x86_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state), &size) != KERN_SUCCESS) {
        return 0;
    }
    vm_address_t address = state.__rip;
    vm_address_t frame = state.__rbp;
#endif
    // System libraries sign the addresses they return to, in the bits above those of an address
    constexpr vm_address_t kAddressBits = (vm_address_t(1) << 47) - 1;
    std::size_t count = 0;
    while (address && (count < addresses.size())) {
        addresses[count++] = address & kAddressBits;
        // The caller's frame, and the address to return to
        std::array<vm_address_t, 2> link{};
        vm_size_t read = 0;
        if (vm_read_overwrite(mach_task_self(), frame, sizeof(link), reinterpret_cast<vm_address_t>(link.data()), &read) != KERN_SUCCESS || (link[0] <= frame)) {
            break;
        }
        frame = link[0];
        address = link[1];
    }
    return count;
}

void printFrame(std::size_t index, vm_address_t address)
{
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(address), &info) || !info.dli_sname) {
        (void) std::printf("    frame #%zu: 0x%zx %s`???\n", index, std::size_t(address), info.dli_fname ? info.dli_fname : "?");
        return;
    }
    const std::unique_ptr<char, decltype(&std::free)> name(abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, nullptr), &std::free);
    const char* const file = std::strrchr(info.dli_fname, '/');
    (void) std::printf("    frame #%zu: 0x%zx %s`%s + %zu\n", index, std::size_t(address), file ? (file + 1) : info.dli_fname, name ? name.get() : info.dli_sname,
                       std::size_t(address - reinterpret_cast<vm_address_t>(info.dli_saddr)));
}

}  // namespace

void printFatalStack()
{
    // In the form of lldb, which can't attach to a program on the CI hosts. The system's sample tool never returned there.
    (void) std::puts("=== Stack trace ===");
    thread_act_array_t threads = nullptr;
    mach_msg_type_number_t threadCount = 0;
    if (task_threads(mach_task_self(), &threads, &threadCount) != KERN_SUCCESS) {
        threadCount = 0;
    }
    const thread_act_t self = pthread_mach_thread_np(pthread_self());
    for (mach_msg_type_number_t i = 0; i < threadCount; ++i) {
        Addresses addresses{};
        std::size_t count = 0;
        if (threads[i] == self) {
            count = std::size_t(backtrace(reinterpret_cast<void**>(addresses.data()), int(addresses.size())));
        } else if (thread_suspend(threads[i]) == KERN_SUCCESS) {
            count = walkStack(threads[i], addresses);
            (void) thread_resume(threads[i]);
        }
        thread_extended_info_data_t info{};
        mach_msg_type_number_t infoCount = THREAD_EXTENDED_INFO_COUNT;
        (void) thread_info(threads[i], THREAD_EXTENDED_INFO, reinterpret_cast<thread_info_t>(&info), &infoCount);
        (void) std::printf("  thread #%u, name = '%s'\n", unsigned(i + 1), info.pth_name);
        for (std::size_t frame = 0; frame < count; ++frame) {
            printFrame(frame, addresses[frame]);
        }
    }
    (void) std::puts("=== End of stack trace ===");
    (void) std::fflush(stdout);
}

#else

void printFatalStack() {}

#endif
