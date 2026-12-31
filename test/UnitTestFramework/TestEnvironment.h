#pragma once

#include <QtCore/QtGlobal>

namespace TestEnvironment {

#ifdef Q_OS_DARWIN
bool hasMetalDevice();
#endif

/// Replaces the application's timings and outside connections for the whole test run: MockLink answers at once, and tests
/// must not reach the user's files, devices or speakers, or the internet. Call it before anything creates the objects that
/// read these.
void apply();

}  // namespace TestEnvironment
