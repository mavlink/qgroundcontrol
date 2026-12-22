#include "FatalStack.h"

#include <QtCore/QtGlobal>

#if __has_include(<execinfo.h>) && !defined(Q_OS_ANDROID)
#include <array>
#include <cstdlib>
#include <execinfo.h>
#include <memory>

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
#include <cstdlib>
#include <unistd.h>

#include <QtCore/QByteArray>

void printFatalStack()
{
    // Without the list of loaded libraries, which is longer than the stacks
    const QByteArray command = "/usr/bin/sample " + QByteArray::number(getpid()) + " 1 100 -mayDie -file /dev/stdout 2>/dev/null | sed -n '/^Call graph:/,/^$/p'";
    (void) std::puts("=== Stack trace ===");
    (void) std::fflush(stdout);
    (void) std::system(command.constData());
    (void) std::puts("=== End of stack trace ===");
    (void) std::fflush(stdout);
}

#else

void printFatalStack() {}

#endif
