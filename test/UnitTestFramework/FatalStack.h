#pragma once

#include <QtCore/QString>

/// Prints the call stack of a fatal message (qFatal, a failed Q_ASSERT, a test function that ran too long): on Windows the
/// calling thread's, on macOS every thread's. Windows ends the process right after it in a way that no crash handler sees.
/// Elsewhere it raises SIGABRT, for which Qt Test prints the stacks, though not on Apple silicon; on Linux this does nothing.
void printFatalStack();

/// The functions the calling thread is in, a line for each, innermost first. Empty where the C library can't tell
/// (Windows, Android).
QString currentStack();
