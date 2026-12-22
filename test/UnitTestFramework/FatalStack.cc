#include "FatalStack.h"

#include <QtCore/QtGlobal>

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

#else

void printFatalStack() {}

#endif
