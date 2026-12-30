#pragma once

namespace TestEnvironment {

/// Shortens the application's timings for the whole test run, as MockLink answers at once. Call it before anything creates
/// the objects that read them.
void apply();

}  // namespace TestEnvironment
