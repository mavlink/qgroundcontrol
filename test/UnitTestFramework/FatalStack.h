#pragma once

/// Prints the call stack of a fatal message (qFatal, a failed Q_ASSERT). Windows ends the process right after it in a way
/// that no crash handler sees; elsewhere it raises SIGABRT, for which Qt Test prints the stack, and this does nothing.
void printFatalStack();
