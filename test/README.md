# QGroundControl Unit Testing

Desktop Debug builds enable `QGC_BUILD_TESTING` by default. Most suites are Qt `QObject` classes built into
`QGCUnitTests`, a program separate from the application. See [specialized test suites](#specialized-test-suites) for QML, portable utilities, GPS and fuzzing.

## Running Tests

Run these commands from the repository root after [setting up the development tools](../tools/README.md#quick-start).

```bash
just configure && just build  # Debug build in build/
just test                     # Unit and Integration, excluding Flaky and Network
just test Unit                # Unit only, with the same exclusions
ctest --test-dir build -R ParameterManagerTest --output-on-failure  # All shards
ctest --test-dir build --rerun-failed --output-on-failure
```

`just test` uses the `default` test preset. Running `ctest --test-dir build -L Unit` directly includes unit suites
labeled `Network` or `Flaky` unless you add `-LE 'Flaky|Network'`. See the [test recipes](../tools/README.md#quality)
to override the filters or parallelism. For another preset, use `ctest --preset <name>`. The
[`check*` CMake targets](../cmake/QGCTest.cmake) build `QGCUnitTests` first, as in `cmake --build build --target check-unit`.

The local `default` configure preset groups up to six lightweight unit suites per process. Both `ctest -R` and
`--rerun-failed` run the whole matching batch. Preview the selection with `ctest --test-dir build -N -R ScheduledTaskTest`.
To isolate a suite, run it directly or [disable batching](../cmake/README.md#tests) with `-DQGC_TEST_BATCH_SIZE=1`.

### Debugging Test Failures

On Linux, use the Debug test program to narrow a failure to one suite, function or data row.

```bash
build/Debug/QGCUnitTests --list-tests --label=Unit,Utilities
build/Debug/QGCUnitTests --unittest:ScheduledTaskTest
build/Debug/QGCUnitTests --unittest:ScheduledTaskTest::_cancellationAndReplacement
build/Debug/QGCUnitTests --unittest:ScheduledTaskTest::_cancellationAndReplacement:manual
```

`--label=Unit,Utilities` matches **either** label with `--list-tests` or a bare `--unittest`. An explicit
`--unittest:<suite>` takes precedence over the label filter. Repeat `--unittest:<suite>::<function>` to select
more functions. See [Unit Test Options](../docs/en/qgc-dev-guide/command_line_options.md#unit-test-options)
for stress runs, shards and JUnit output.

- Set `QGC_TEST_VERBOSE=1` for more detail. Check the slowest functions at the end of the suite's output for
  blocking operations before raising a timeout.
- Set `QGC_TEST_TIMINGS` to a directory for one JSON Lines file per process. The first record gives startup
  time. Each suite records setup, rows (including per-row init and cleanup), and teardown in milliseconds.
- Set `QGC_TEST_ORDER=reverse` or use an unsigned seed such as `QGC_TEST_ORDER=7729` to reorder suites in
  each batch. Unset it before running the replay command printed on failure, which includes earlier suites.
- To replay a RapidCheck failure, prefix the test command with the printed `RC_PARAMS` value. It includes
  the seed and any nondefault settings, such as `RC_PARAMS="seed=7729 max_success=500"`.
- For failures that occur only in parallel, check shared resources. On Linux, `just stress ScheduledTaskTest`
  runs concurrent copies with isolated settings and caches. For batch-only failures, check what `cleanup()`
  leaves in singletons.
- Failed UI tests save window screenshots in `failure-screenshots/` under the test's temporary directory.
  CI uploads them with the test results.

## Writing Tests

Extend the nearest existing suite under `test/`, mirroring `src/`. Give each test one observable behavior and a
specific regression to catch. Cover edge cases and failure paths. Fold variations into data rows with `_data()`
and `QFETCH`, as in [`QGCCompressionTest::_testKindFromName`](Utilities/Compression/QGCCompressionTest.cc).

### Declare and implement a suite

Choose the [narrowest base class](#base-classes) that provides the fixtures you need. This shortened example
from [`ScheduledTaskTest`](Utilities/Timing/ScheduledTaskTest.cc) checks that replacing a task cancels the old callback.

Declare the test slot in `ScheduledTaskTest.h`.

```cpp
#pragma once

#include "UnitTest.h"

class ScheduledTaskTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _cancellationAndReplacement();
};
```

Implement the slot and register the suite in `ScheduledTaskTest.cc`. Putting `UT_REGISTER_TEST` in the header
registers the suite once per translation unit that includes it.

```cpp
#include "ScheduledTaskTest.h"

#include "ManualScheduler.h"
#include "ScheduledTask.h"

void ScheduledTaskTest::_cancellationAndReplacement()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    ScheduledTask task(&scheduler, this);
    int calls = 0;
    QVERIFY(task.schedule(10ms, [] { QFAIL("Replaced callback ran"); }));
    QVERIFY(task.schedule(5ms, [&] { ++calls; }));
    QVERIFY(scheduler.advanceBy(10ms));
    QCOMPARE(calls, 1);
}

UT_REGISTER_TEST(ScheduledTaskTest)
```

### Register in CMakeLists.txt

Add the suite to the matching `add_qgc_test_suites()` call in its directory. The directory's test group compiles the
suite and links it into the shared `QGCUnitTests` runner. The same call registers the suite with CTest.

```cmake
add_qgc_test_suites(LIGHTWEIGHT ScheduledTaskTest LABELS Unit Utilities)
```

Use `LIGHTWEIGHT` for suites that need only `QCoreApplication`. When every named suite is lightweight and
`--onscreen` is absent, the runner skips GUI, settings and map startup. `qgcApp()` is null, and QML, vehicles,
`SettingsManager` and the tile cache are unavailable. Lightweight unit suites in the same call can share a process.
List a lightweight suite that takes more than about half a second under `SEPARATE` to run it alone.

| Option                           | Effect                                                                                           |
| -------------------------------- | ------------------------------------------------------------------------------------------------ |
| `TIMEOUT <seconds>`              | Overrides the label timeout. Long tests usually use `${QGC_TEST_TIMEOUT_EXTENDED}`.              |
| `RESOURCE_LOCK <name>`           | Tests sharing hardware or a fixed resource (e.g. `Joystick`)                                     |
| `SHARDS <n>`                     | Splits functions across parallel entries such as `ParameterManagerTest.1` and `.2`               |
| `PROCESSORS <n>`                 | Reserve 2 CTest slots for a CPU-bound test or 1 (the default) otherwise                          |
| `ENV_MODIFICATION`, `SKIP_REGEX` | CTest `ENVIRONMENT_MODIFICATION`, `SKIP_REGULAR_EXPRESSION`                                      |

- Shards take every n-th function by default. To balance uneven suites, use `QGC_TEST_TIMINGS` to sum each
  function's rows and add estimates such as `Q_CLASSINFO("durationMs._testPlaysMockStreams", "9800")` to the
  suite. The runner assigns the longest functions first, keeping data rows together. Empty shards fail.
- Add group-specific sources with `target_sources(${_qgc_test_target} PRIVATE ...)`. `add_qgc_test()` registers
  a second suite defined in another suite's files.
- Put group dependencies in the matching `qgc_add_test_group()` call in [test/CMakeLists.txt](CMakeLists.txt).
  Use `QGCTestSupport` for dependencies shared by the runner and all groups. Configure rejects test include
  directories on `QGCCore`.

### Labels and timeouts

Give each suite a kind (`Unit` or `Integration`), its area and any applicable labels below.

| Label | Meaning |
| --- | --- |
| `Network` | Needs network access. Only manual Linux coverage runs include it in CI. |
| `Flaky` | [Fails despite CI's retry](#ci-retries-and-the-flaky-label). Same exclusions as `Network`. |
| `NoSanitizer` | Both `Linux-sanitizers` and `Linux-tsan` exclude it. |
| `NoThreadSanitizer` | Only `Linux-tsan` excludes it. Explain why at registration. |
| `StockUI` | Checks UI that custom builds replace. Custom builds exclude it. |
| `GPU` | Skips when the required GPU support is unavailable. |
| `GPS` | Applies to every test under `test/GPS`. |
| `Fuzz` | Exercises a fuzz harness with smoke tests. |

CTest uses the first matching timeout below unless the suite sets `TIMEOUT`. Sanitizer, coverage and MSVC Debug
builds raise the [default limits](../cmake/README.md#tests).

| Label | Default | Raised minimum |
| --- | ---: | ---: |
| `Slow` | 180 s | 540 s |
| `Integration` | 120 s | 360 s |
| `Unit` | 120 s | 180 s |
| Other | 120 s | 270 s |

For a batch, CTest multiplies the suite timeout by the number of suites. Qt Test still limits each function to
two thirds of the **single-suite** timeout. For example, six 120-second suites share 720 seconds, but each
function still has 80 seconds. On timeout Qt Test aborts and prints stacks, or just the function name on Windows.

## Fixtures and Test Isolation

### Base classes

| Class                             | Use for                                            |
| --------------------------------- | -------------------------------------------------- |
| `UnitTest`                        | No special setup                                   |
| `StateMachineTest`                | `QStateMachine`-based controllers                  |
| `CommsTest`                       | LinkManager/MockLink, no vehicle connected for you |
| `TerrainTest`                     | Terrain heights                                    |
| `OfflineMissionTest`              | Mission logic without a vehicle                    |
| `VehicleTest`                     | A connected MockLink vehicle (PX4)                 |
| `VehicleTestNoInitialConnect`     | A PX4 vehicle without the initial connect sequence |
| `VehicleTestManualConnect`        | The test calls `_connectMockLink()` itself         |
| `ParameterTest`                   | `VehicleTest` for ParameterManager                 |
| `MissionTest`                     | `VehicleTest` for MissionController on a vehicle   |
| `QmlComponentTest`                | One QML component, in a window if it needs one     |
| `QmlVehicleTest`                  | A QML component with a manually connected vehicle  |
| `QmlUITestBase`                   | Navigation and layout of the whole UI              |

### Setup and cleanup

- When overriding fixture slots, call the base setup first and base cleanup last. A `QSKIP` in `init()` skips
  `cleanup()`, so skip before calling `UnitTest::init()` or inside the test function. Cache expensive capability
  probes in a suite member to avoid repeating the timeout for each skipped test.
- `UnitTest` restores app settings after each test and fails tests that leave vehicles or links behind.
  You can change a `SettingsFact` directly without restoring its value yourself.
- Use `writeTempFile()` or `tempFilePath()` for a fresh directory per function or data row. CTest gives each
  process its own `TMPDIR` (`TMP` and `TEMP` on Windows) under `build/test-tmp/`. Use ephemeral ports for local
  network fixtures.

### MockLink vehicles

`VehicleTest` connects a fresh PX4 vehicle in `init()`. Call `setAutopilotType()` in the constructor for another firmware.
Use `VehicleTestManualConnect` to control when it connects.
For a custom `MockConfiguration`, pass a function that starts the link to `_connectMockLink()`.
`connectAdditionalVehicle()` adds a second vehicle. The fixture disconnects both during cleanup by default.

Call [`setShareVehicle()`](UnitTestFramework/BaseClasses/VehicleTest.h) in the constructor only when every test
can reuse one connection. The fixture restores parameters, home position, flight mode and selected MockLink state.
Use a fresh vehicle for connection or disconnection tests, downloaded missions, and changes to state that
`MockLink::restoreTestState()` leaves intact, such as the simulated FTP server.

### Log messages

Unexpected logs fail tests, including warnings during startup, `initTestCase()` and `cleanupTestCase()`.
Use the following pair to require a message. The `check-no-qtest-ignore-message` hook rejects `QTest::ignoreMessage`.

```cpp
expectLogMessage("MAVLink.LibEvents.HealthAndArmingCheckReport", QtWarningMsg,
                 QRegularExpression(QStringLiteral("Flight mode group not set")));
somethingThatLogs();
verifyExpectedLogMessage();  // cleanup() fails the test without this call
```

Use `ignoreLogMessage()` only for environment-dependent noise. It applies to the current row.
Register it in `initTestCase()` to cover the whole suite, including setup and teardown.

## Waiting, Signals and Manual Clocks

### Waiting

Wait for an observable condition with `QTRY_VERIFY_WITH_TIMEOUT` or `QTRY_COMPARE_WITH_TIMEOUT`. Avoid fixed
`QTest::qWait(N)` delays and polling loops. Use [`TestTimeout`](UnitTestFramework/TestTimeout.h) for wait limits.
Short, medium and long waits default to 1, 5 and 30 seconds locally and double on CI. Explain any literal
timeout in a comment. An operation with several long waits shares one `QDeadlineTimer(TestTimeout::longDuration())`
among them, so that it reports its failure before Qt Test aborts the function.

```cpp
QTRY_VERIFY_WITH_TIMEOUT(thing.ready(), TestTimeout::shortDuration());
QTRY_COMPARE_WITH_TIMEOUT(thing.count(), 3, TestTimeout::mediumDuration());
QVERIFY_SIGNAL_WAIT(spy, TestTimeout::shortMs());          // A new emission
QVERIFY_SIGNAL_COUNT_WAIT(spy, 3, TestTimeout::shortMs()); // Includes earlier emissions
```

`QVERIFY` and `QCOMPARE` return only from the function they are in. Wrap a helper that verifies in
`QVERIFY_NO_FAILURE(_helper());` to stop the caller on failure. Use `QVERIFY_NO_FAILURE();` to check prior statements.

### Signals and UI events

- Create or clear the spy **before** the operation. Use `QVERIFY_SIGNAL_COUNT_WAIT` if the signal may already
  have fired. Like `QSignalSpy::wait()`, `QVERIFY_SIGNAL_WAIT` waits for a new emission.
- To check that nothing fired, wait for the operation's completion signal and check the spy is empty. For synchronous
  calls, check immediately. `QVERIFY_NO_SIGNAL_WAIT` and `QVERIFY_SIGNAL_COUNT_STAYS` count from spy creation or
  clearing and take the full timeout on success. Keep those waits short.
- A spy records on the emitting thread. For continuous signals from another thread, such as MockLink's
  `bytesReceived`, connect a lambda with a context object.
- An asynchronous `Loader` can show an item before it accepts input. `clickButton()` waits for readiness.
  Call `waitForItemReady()` before dragging. For negative checks after completion and inside `QTRY_*`, use
  `findVisibleItem(root, name, 0)`.
- After a failure, `QSignalSpy::wait()` and the signal wait macros return immediately. In teardown,
  use `QTest::qWaitFor(condition, timeout)` to let pending work finish before asserting.
- MockLink sends MAVLink v1 until QGC's first v2 message. QGC drops v1 messages except HEARTBEAT and RADIO_STATUS.
  The first 1 Hz telemetry batch follows the upgrade, so two batches take about a second.

### MultiSignalSpy

Call `spy.init(obj)` on a [`MultiSignalSpy`](UnitTestFramework/MultiSignalSpy.h) to watch all of an object's signals.
`onlyEmittedOnce()` also checks that no other signal fired. `waitForSignal()` accepts earlier emissions.

### Manual clocks

When testing a deadline or retry, inject a [`ManualScheduler`](Utilities/Timing/Support/ManualScheduler.h).
Advance one deadline at a time with `advanceToNext(maxDelay)` or a known interval with `advanceBy(duration)`. A single advance
can also run retries scheduled by earlier callbacks. Check [`TestEnvironment::apply()`](UnitTestFramework/TestEnvironment.cc)
for the timings and MockLink defaults the runner sets before startup.

For parameter loading, use `VehicleTestManualConnect` and call `useManualClock(ClockTarget::Parameters)`
before connecting. Wait for MockLink to process each attempt before advancing the returned clock, as in
[`ParameterManagerTest`](Vehicle/Parameters/ParameterManagerTest.cc). Additional targets share the vehicle's clock.
The fixture disconnects a vehicle using manual time after the test. For FTP and mission transfers, use
[`TestFixtures::runTransfer()`](UnitTestFramework/Fixtures/VehicleTime.h) to deliver replies before advancing deadlines.

## Continuous Integration

CI registers suites individually and runs `Unit` and `Integration` separately. CI and `just test` give CTest
two slots per CPU. Most tests take one slot and UI tests take both. On Linux, use `just test-release` to build
and test the optimized configuration.

### CI Retries and the `Flaky` Label

CI retries failed CTest entries once unless a failure contains a sanitizer report or more than five tests failed.
A second failure fails the job. A pass on retry appears in the job summary, a "Flaky test" warning, the pull request's
Build Results comment and a `<flakyFailure>` element in the JUnit report. Local `just test` runs never retry.

Investigate a pass on retry as a [timing or isolation failure](#debugging-test-failures). Use `Flaky` only when
a test fails often enough to fail twice in a row and the cause cannot be fixed yet. This removes it from every
pull request and push run. Only manual Linux coverage runs include `Flaky` and `Network` tests.

### Sanitizers and Coverage

```bash
cmake --workflow --preset Linux-sanitizers   # ASan + UBSan + LSan, requires QT_ROOT_DIR
ctest --preset Linux-sanitizers -R ScheduledTaskTest
cmake --workflow --preset Linux-tsan         # ThreadSanitizer, requires QT_ROOT_DIR
just coverage                                # build/Linux-coverage, Unit then Integration, HTML + XML report
```

`Linux-sanitizers` excludes `NoSanitizer` and turns on leak detection (`QGC_TEST_DETECT_LEAKS`, otherwise `OFF` because
LSan needs `ptrace` permission, which containers and Yama often deny). See [coverage options](../tools/README.md#coverage_reportpy).

CTest overrides the shell's `*SAN_OPTIONS` with `halt_on_error=1` and the generated suppression files.
Run the test binary directly to try other options.

ThreadSanitizer (TSan) needs a separate build from ASan. It misses code started with `QThread::create()`
because the thread's function runs inside an ignored `libstdc++` call.

Qt, GLib and GStreamer aren't built with TSan, so the tests ignore those libraries' own accesses, and TSan misses their
futex-based locks and cross-thread handoffs. `QtWaitConditionForTsan.cc` and `GLibLocksForTsan.cc` show it the locks
that `QWaitCondition` and GStreamer take. Before suppressing a report (`cmake/modules/Sanitizers.cmake`), check that
what orders its two accesses is something TSan can't see.

## Specialized Test Suites

### QML tests

Put `tst_*.qml` files in [QmlTesting/tests](UnitTestFramework/QmlTesting/tests). Run them in the separate
`QGCQmlQuickTests` executable with `ctest --test-dir build -R QmlQuickTests`.
In C++, reuse the QML engine through `QmlComponentTest::createQml()`, `showQml()` or `TestFixtures::QmlFactory`.
A `Loader` can replace an item, so look it up through [`QmlItems`](UnitTestFramework/QmlTesting/QmlItems.h)
or an [item helper](QmlUITests/Items) each time.

### Portable utility tests

Portable suites reuse the same test bodies in standalone Qt Test executables (`Portable.*` in CTest).
See the [CI platform notes](../.github/ci-notes/platforms.md#tests) for the builds that run them, including Linux ARM64.
Use `PortableTest` and `QGC_REGISTER_PORTABLE_TEST`, then add the suite to [`Portable/CMakeLists.txt`](Portable/CMakeLists.txt).
You can use `UnitTestBase` and the fixtures listed there. QGCApplication, vehicles and QML are unavailable.

```bash
cmake -S . -B build -DQGC_BUILD_PORTABLE_TESTS=ON
cmake --build build --target portable-tests --parallel 8
ctest --test-dir build --build-config Debug --output-on-failure -L Portable
```

### GPS golden transcripts

`GPSGoldenTranscriptTest` checks receiver commands, baud changes and decoded events against
[expected transcripts](GPS/Core/Protocols/golden) on a virtual clock. See the
[driver](GPS/Core/Protocols/Support/GoldenTranscript.h) and [format](GPS/Core/Protocols/Support/GoldenFormat.cc).
Regenerate transcripts only for an intentional behavior change and review the diff. Update mode also removes
files that no scenario produces.

```bash
QGC_GPS_GOLDEN_UPDATE=1 ctest --test-dir build -R GPSGoldenTranscriptTest
```

### Standalone GPS build and hardware runner

[`test/GPS/Standalone`](GPS/Standalone/CMakeLists.txt) builds the receiver qualification runner and NTRIP decoder
smoke test without the application. Set `QT_ROOT_DIR` to your Qt kit directory (on Linux, the directory ending in
`gcc_64`). Use Clang for the ASan and UBSan libFuzzer harnesses and Release to keep the protocol smoke test within
its timeout. ClusterFuzzLite runs the harnesses with ASan alone.

```bash
cmake -S test/GPS/Standalone -B build-gps -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" -DQGC_GPS_LIBFUZZER=ON
cmake --build build-gps && ctest --test-dir build-gps --output-on-failure
build-gps/Hardware/QGCGPSHardwareRunner --action inspect --model f9p --fault survey-running
```

The runner uses a scripted receiver unless given a serial or TCP transport, which opens real hardware. `inspect`
only sends queries. It never starts streaming or changes settings. Configuring physical hardware requires
`--allow-reconfigure`, and discarding an existing survey also `--allow-survey-restart`.

### Compression fuzzers

`test/Utilities/Compression/Fuzz/Standalone` builds `QGCCompression` with every optional format, without the
application. ClusterFuzzLite runs its two libFuzzer harnesses on pull requests. To run one locally, use Clang
and set `QT_ROOT_DIR` to your Qt kit directory.

```bash
cmake -S test/Utilities/Compression/Fuzz/Standalone -B build-fuzz -G Ninja -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$PWD/build-fuzz/bin" \
  -DQGC_COMPRESSION_LIBFUZZER=ON
cmake --build build-fuzz
build-fuzz/bin/qgc_compression_fuzz_smoke test/Utilities/Compression --write-corpus build-fuzz/seeds
build-fuzz/bin/qgc_compression_extraction_fuzzer -max_total_time=60 build-fuzz/seeds
```

### Manual test plans

`plans/` holds `.plan` files for checking 2D/3D mission display by hand (not for flying).
`PlanMasterControllerTest::_testManualTestPlansLoad` keeps them loadable.

- One per MockLink home location and PX4/ArduPilot vehicle type: start a MockLink with the matching home, load the plan
  in Plan View and upload it. Regenerate them with `test/plans/generate_test_plans.py` after changing the generator.
- `Monument-Valley-*.plan`: low places and hits over real terrain. `TerrainProfileTest` checks them against the published
  terrain tiles in `test/Terrain`, so changing a plan means working out its expected clearances again.
