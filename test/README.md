# QGroundControl Unit Testing

Tests are Qt `QObject` classes built into the application in test builds (`QGC_BUILD_TESTING`, on by default in Debug).
Each subclasses a base class below and self-registers with `UT_REGISTER_TEST`; there is no central list to update.
Agent guidance (naming, review process, architecture patterns) lives in [AGENTS.md](../AGENTS.md).

## Running Tests

```bash
just configure && just build                        # Debug build in build/
just test                                           # Unit|Integration, excluding Flaky|Network
LABELS=Slow EXCLUDE=Flaky JOBS=4 just test          # Override labels, exclusions, parallelism
ctest --test-dir build -R ParameterManagerTest      # By name regex (includes all of a suite's shards)
ctest --test-dir build -L Unit --output-on-failure  # By label (-LE excludes)
ctest --test-dir build --rerun-failed
```

`just test` uses the `default` test preset in `build/`. For a preset with its own build directory, run
`ctest --preset <name>`. The local `default` configure preset groups up to six lightweight unit suites per process.
`ctest -R MyTest` and `--rerun-failed` run the whole matching batch. Run `--unittest:MyTest` to isolate one suite
or configure with `-DQGC_TEST_BATCH_SIZE=1` to disable batching.

CI registers suites individually and runs `Unit` and `Integration` separately. CI and `just test` give CTest two
slots per CPU. Most tests take one slot and UI tests take both (`PROCESSORS`). Settings, cache and temporary
directories are isolated per process and local network fixtures use ephemeral ports.

The binary (`build/Debug/QGroundControl` on Linux) also runs tests directly:

```bash
./QGroundControl --list-tests --label=Unit,Utilities             # --label is optional
./QGroundControl --unittest:MyTest                               # One suite
./QGroundControl --unittest:MyTest::_myBehavior                  # One test function; repeat the option for more
./QGroundControl "--unittest:MyTest::_myBehavior:my row"         # One data row
./QGroundControl --unittest --label=Unit                         # All but standalone suites, optionally by label
./QGroundControl --unittest:MyTest --unittest-output:results.xml # JUnit XML in results-MyTest.xml
./QGroundControl --unittest:MyTest --unittest-stress:50          # 50 iterations
./QGroundControl --unittest:MyTest --unittest-shard:2/3          # Every 3rd test function, starting at the 2nd
```

The `check*` CMake targets (`cmake --build build --target check`) build the application first: `check`, `check-unit`,
`check-integration` (one at a time), `check-fast` (excludes `Slow`), `check-ci` (excludes `Flaky|Network`),
`check-flaky` (repeats until failure, excluding `Network`), and `check-missionmanager`, `check-vehicle`,
`check-utilities`, `check-mavlink`, `check-comms`.

### CI Retries and the `Flaky` Label

CI reruns the failed tests of a CTest run once (`tools/ci/compile/cmake_helper.py ctest`). A test that fails twice fails
the job. One that passes the second time does not, but is reported as passed on retry in the job summary, a "Flaky test"
warning, the pull request's Build Results comment, and a `<flakyFailure>` element in the `test-results-*` JUnit report.
Nothing is rerun when a failure contains a sanitizer report or more than five tests failed. Local runs never retry.

A test that passed on retry still has a bug, usually a timing assumption. On Linux, reproduce it with
`just stress MyTest`, which runs more copies at once than there are CPUs, each with its own settings and cache, and fix
the cause. Add the `Flaky` label only to a test that fails often enough to fail twice in a row and cannot be fixed yet:
it removes the test from every pull request and push run. Only manual dispatches of the Linux workflow (coverage job)
still run `Flaky` and `Network` tests.

## Writing Tests

A few strong tests beat many redundant ones.

- One behavior per test, one reason to fail. Fold permutations into a data-driven test (`_data()` + `QFETCH`, as in
  `Utilities/Compression/QGCCompressionTest.cc` `_testKindFromName`).
- Test observable behavior, not private state or call order; prioritize edge cases and failure paths; don't test Qt or
  the standard library.
- If you can't name the regression a test catches, don't add it. Before extending a suite, read it and consolidate into
  the nearest existing test.

### Base classes

Pick the narrowest one that provides the fixtures you need.

| Class                             | Use for                                            |
| --------------------------------- | -------------------------------------------------- |
| `UnitTest`                        | No special setup                                   |
| `StateMachineTest`                | `QStateMachine`-based controllers                  |
| `CommsTest`                       | LinkManager/MockLink, no vehicle connected for you |
| `TerrainTest`                     | Terrain heights                                    |
| `OfflineMissionTest`              | Mission logic without a vehicle                    |
| `VehicleTest`                     | A connected MockLink vehicle (PX4)                 |
| `VehicleTestAPM`                  | ... ArduPilot                                      |
| `VehicleTestBetaflight`           | ... Betaflight                                     |
| `VehicleTestNoInitialConnect`     | ... which never runs the initial connect           |
| `VehicleTestManualConnect`        | The test calls `_connectMockLink()` itself         |
| `ParameterTest`                   | `VehicleTest` for ParameterManager                 |
| `MissionTest`                     | `VehicleTest` for MissionController on a vehicle   |
| `QmlComponentTest`                | One QML component, in a window if it needs one     |
| `QmlVehicleTest`                  | ... of a vehicle that the test connects            |
| `QmlUITestBase`                   | Navigation and layout of the whole UI              |

```cpp
#include "UnitTest.h"

class MyTest : public UnitTest
{
    Q_OBJECT
private slots:
    void _myBehavior();  // init()/cleanup()/initTestCase()/cleanupTestCase() are optional
};

UT_REGISTER_TEST(MyTest)
```

List a suite after `LIGHTWEIGHT` in `add_qgc_test_suites` if it needs only `QCoreApplication` (no QML, vehicles,
`SettingsManager` or tile cache; `qgcApp()` is null). CTest and `--unittest:<name>` runs then skip GUI, settings and map
engine startup, if **every** named suite is lightweight and `--onscreen` isn't given. Lightweight unit suites of one call
can share a process. List one that takes more than about half a second after `SEPARATE` instead, so it runs alone.

Write files with `writeTempFile()` or to `tempFilePath()`: the folder is new for each test function and data row, and
removed after it.

`_connectMockLink()` also takes a function that starts the link, for a vehicle that needs its own `MockConfiguration`;
`connectAdditionalVehicle()` adds one beside it. Both are disconnected after the test. A suite whose functions can use
one vehicle calls `setShareVehicle()` in its constructor, which saves a connect for each of them.

After each test, `UnitTest` gives every app setting its earlier value, so set facts directly and don't restore them. It
fails a test that leaves a vehicle or link behind. A UI test that fails saves a picture of the window under
`failure-screenshots/` in its `TMPDIR`, which CI uploads with the test results.

### Register in CMakeLists.txt

`add_qgc_test_suites()` adds each suite's `.cc` and `.h` to the `QGCUnitTests` object library, which the application
links, and registers it with CTest.

```cmake
target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(MyTest Parsing/MyParserTest LABELS Unit)
add_qgc_test_suites(MyUITest LABELS Integration Vehicle SHARDS 3)
```

| Option                           | Effect                                                                                           |
| -------------------------------- | ------------------------------------------------------------------------------------------------ |
| `TIMEOUT <seconds>`              | Overrides the label timeout; long tests usually use `${QGC_TEST_TIMEOUT_EXTENDED}`               |
| `RESOURCE_LOCK <name>`           | Tests sharing hardware or a fixed resource (e.g. `Joystick`)                                     |
| `SHARDS <n>`                     | Splits the test functions across entries `MyTest.1` .. `MyTest.n` that can run in parallel       |
| `PROCESSORS <n>`                 | CTest slots, of two per CPU: 2 for a test that keeps a CPU busy, otherwise 1 (the default)       |
| `ENV_MODIFICATION`, `SKIP_REGEX` | CTest `ENVIRONMENT_MODIFICATION`, `SKIP_REGULAR_EXPRESSION`                                      |

- A shard gets every n-th function in declaration order (data rows stay together). A shard that selects none fails, so
  lower `SHARDS` when a class loses functions.
- Add other sources, such as shared fixtures, with `target_sources(QGCUnitTests PRIVATE ...)`. `add_qgc_test()`
  registers a second suite defined in another suite's files.
- Test include directories and support libraries go on `QGCUnitTests`, never the application target: its objects would
  recompile whenever a test directory is added, and configure fails on an include directory under `test/`.
- Each test has its own `TMPDIR` (`TMP`/`TEMP` on Windows) under `build/test-tmp/`, so temporary files need no lock.

### Labels and timeouts

A suite's labels are the `LABELS` it has in CMake: its kind (`Unit` or `Integration`), its area and any label below.

The CTest timeout is 180s for `Slow`, else 120s for `Integration`, else 60s for `Unit`, else 90s. Sanitizer and coverage
builds raise these to 540, 360, 180 and 270s. A test function that takes 5s more than half of
that aborts and prints the stacks (Windows: only its name).

Labels with effects beyond filtering by area:

| Label               | Meaning                                                                                          |
| ------------------- | ------------------------------------------------------------------------------------------------ |
| `Network`           | Needs network; excluded from PR runs, run by manual Linux coverage runs                          |
| `Flaky`             | [Fails despite CI's retry](#ci-retries-and-the-flaky-label); excluded like `Network`             |
| `NoSanitizer`       | Incompatible with ASan/UBSan; excluded by sanitizer CI and the `Linux-sanitizers` preset         |
| `NoThreadSanitizer` | Fails under TSan for a reason given where it is registered; excluded by the `Linux-tsan` preset  |
| `StockUI`           | Asserts stock UI that custom builds replace; excluded from Custom Build tests                    |
| `GPU`               | Uses the host's GPU when it has one; skips without one                                           |
| `GPS`               | Put on every test under `test/GPS`                                                               |
| `Fuzz`              | Fuzz harness smoke runs on fixed inputs, without libFuzzer                                       |

### Waiting

Use `TestTimeout::shortMs()` (1s, 2s on CI), `mediumMs()` (5s, 10s) or `longMs()` (30s, 60s), or the `*Duration()`
chrono forms, instead of literal milliseconds. If a literal is necessary, comment why.

```cpp
QVERIFY_SIGNAL_WAIT(spy, TestTimeout::shortMs());          // A new emission
QVERIFY_SIGNAL_COUNT_WAIT(spy, 3, TestTimeout::shortMs()); // spy.count() >= 3
QVERIFY_NO_SIGNAL_WAIT(spy, 250);                          // None since the spy was created or cleared
QVERIFY_SIGNAL_COUNT_STAYS(spy, 2, 250);                   // Those two, and no more
QVERIFY_TRUE_WAIT(condition, TestTimeout::shortMs());
QCOMPARE_TRUE_WAIT(actual, expected, TestTimeout::shortMs());
QVERIFY(UnitTest::waitForCondition([&]() { return thing.ready(); }, TestTimeout::shortMs(), QStringLiteral("thing.ready()")));
```

`QVERIFY` and `QCOMPARE` return only from the function they are in. After a helper that verifies, use
`QVERIFY_NO_FAILURE(_helper());` (or `QVERIFY_NO_FAILURE();` after the fact) rather than a hand-written
`if (QTest::currentTestFailed()) { return; }`.

In a `VehicleTest`, `auto& clock = useManualClock(ClockTarget::Parameters);` lets the test advance parameter deadlines.
Call it before connecting to cover initial load. Additional targets share that vehicle's clock. Wait for MockLink to
process each attempt before advancing time. A vehicle using manual time is disconnected after the test.

- Never sleep with `QTest::qWait(N)` (the `check-no-fixed-qwait` hook rejects non-zero literals in `test/`) or poll in a
  `qWait` loop.
- `QVERIFY_SIGNAL_WAIT` calls `QSignalSpy::wait()`, so a signal already in the spy doesn't count. Use
  `QVERIFY_SIGNAL_COUNT_WAIT` when it may already have fired. A spy records on the emitting thread: for a signal that
  another thread keeps emitting, such as MockLink's `bytesReceived`, connect a lambda with a context object instead.
- `QVERIFY_NO_SIGNAL_WAIT` and `QVERIFY_SIGNAL_COUNT_STAYS` count from when the spy was created or cleared: do that
  before the operation, or they miss what it emits synchronously. They always burn the full timeout: keep it to a few
  hundred ms and after a wait that proves state has settled. Better, use a positive barrier: send a trailing valid input
  and expect exactly one signal, or wait for the terminal signal and check the spy is empty. If the reply is handled
  synchronously, check right after the call. In UI tests, use `findVisibleItem(root, name, 0)` for negative checks after a
  positive barrier and inside `QTRY_*`.
- An item in an asynchronous `Loader` is visible before it takes input. `clickButton()` waits for that; call
  `waitForItemReady()` before a `dragMouse()` that starts on an item.
- Once the test function has failed, `QSignalSpy::wait()` and the two signal wait macros return immediately. Teardown
  helpers must poll with `QTest::qWaitFor(condition, timeout)` and settle before asserting.
- MockLink sends MAVLink v1 until QGC's first v2 message, and QGC drops v1 messages other than HEARTBEAT and
  RADIO_STATUS. Its first 1 Hz telemetry batch (SYS_STATUS, battery, HOME_POSITION, ...) follows that upgrade, so a test
  needing two batches waits about a second.

### Log messages

Every test runs with strict log checking: an unexpected log message fails it, and so does a warning while the application
starts, in `initTestCase()` or in `cleanupTestCase()`. `QTest::ignoreMessage` is banned (`check-no-qtest-ignore-message`).

```cpp
expectLogMessage("MAVLink.LibEvents.HealthAndArmingCheckReport", QtWarningMsg,
                 QRegularExpression(QStringLiteral("Flight mode group not set")));
somethingThatLogs();
verifyExpectedLogMessage();  // Required; cleanup() fails the test without it
```

Prefer this pair, which also asserts that the message was emitted. Use `ignoreLogMessage()` only for environment-dependent
noise. It applies to the current row. Register it in `initTestCase()` to cover the whole suite, including setup and teardown.

### MultiSignalSpy

[`MultiSignalSpy`](UnitTestFramework/MultiSignalSpy.h) watches all of an object's signals: `spy.init(obj)`, then
`emittedOnce()`, `onlyEmittedOnce()` (no other signal fired), `notEmitted()`, `count("sig")`,
`argument<int>("sig")`, `clearAllSignals()` or `waitForSignal()`, which unlike `QSignalSpy::wait()` also accepts an
earlier emission.

## Other Test Suites

### QML tests

The CTest entry `QmlQuickTests` runs the `tst_*.qml` files in the separate `QGCQmlQuickTests` executable; put real QML tests there.
A C++ suite makes QML items with `createQml()` or `showQml()` of `QmlComponentTest`, or with `TestFixtures::QmlFactory`,
not in an engine for each function. Look items up through [`QmlItems`](UnitTestFramework/QmlTesting/QmlItems.h) or a helper
based on it ([`Items/`](QmlUITests/Items)) instead of keeping pointers: a `Loader` can replace them.

### Portable utility tests

Windows x64 and the macOS Release CI leg also build standalone Qt Test executables (`Portable.*` CTest entries) from the
same test bodies and utility libraries, without QGCApplication, vehicles or QML. Write such a suite with `PortableTest`
and `QGC_REGISTER_PORTABLE_TEST`, and add it in [`Portable/CMakeLists.txt`](Portable/CMakeLists.txt). It can use what
`UnitTestBase` offers (waits, `TestTimeout`, `expectLogMessage()`) and the fixtures that the CMake file lists, but nothing
that needs the application.

```bash
cmake -S . -B build -DQGC_BUILD_PORTABLE_TESTS=ON
cmake --build build --target portable-tests --parallel 8
ctest --test-dir build --build-config Debug --output-on-failure -L Portable
```

### GPS golden transcripts

`GPSGoldenTranscriptTest` pins the native GPS receiver protocols on a virtual clock: the bytes sent to the receiver, baud
changes and decoded events for each scenario, and the events decoded from `test/GPS/Core/Protocols/corpus/` and
`fixtures/`. Expected transcripts are in `golden/`; see
[`GoldenTranscript.h`](GPS/Core/Protocols/Support/GoldenTranscript.h) for the driver seam and
[`GoldenFormat.cc`](GPS/Core/Protocols/Support/GoldenFormat.cc) for the format.

Rewrite the goldens only for a deliberate, justified behaviour change, then review the diff. Update mode also removes
files no scenario produces:

```bash
QGC_GPS_GOLDEN_UPDATE=1 ctest --test-dir build -R GPSGoldenTranscriptTest
```

### Standalone GPS build and hardware runner

`test/GPS/Standalone` builds `QGCGPSCore` and `QGCNTRIPHttp` without the application, with the receiver qualification
runner and the NTRIP decoder smoke test. With Clang, `-DQGC_GPS_LIBFUZZER=ON` adds libFuzzer harnesses under ASan and
UBSan, which ClusterFuzzLite runs on pull requests with ASan alone:

```bash
cmake -S test/GPS/Standalone -B build-gps -DCMAKE_CXX_COMPILER=clang++ -DQGC_GPS_LIBFUZZER=ON
cmake --build build-gps && ctest --test-dir build-gps
build/Debug/QGCGPSHardwareRunner --action inspect --model f9p --fault survey-running  # u-blox base, scripted receiver
```

The runner uses a scripted receiver unless given a serial or TCP transport, which opens real hardware. `inspect` only
sends queries: it never starts streaming or changes settings. Configuring physical hardware requires
`--allow-reconfigure`, and discarding an existing survey also `--allow-survey-restart`.

### Compression fuzzers

`test/Utilities/Compression/Fuzz/Standalone` builds `QGCCompression` with every optional format, without the
application. ClusterFuzzLite runs its two libFuzzer harnesses on pull requests. To run one, with Clang:

```bash
cmake -S test/Utilities/Compression/Fuzz/Standalone -B build-fuzz -G Ninja -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_PREFIX_PATH=<Qt>/gcc_64 -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$PWD/build-fuzz/bin" \
  -DQGC_COMPRESSION_LIBFUZZER=ON
cmake --build build-fuzz
build-fuzz/bin/qgc_compression_fuzz_smoke test/Utilities/Compression --write-corpus build-fuzz/seeds
build-fuzz/bin/qgc_compression_extraction_fuzzer -max_total_time=60 build-fuzz/seeds
```

### Manual test plans

`plans/` holds `.plan` files for checking 2D/3D mission display by hand (not for flying), one per MockLink home location
and PX4/ArduPilot vehicle type. Start a MockLink with the matching home, load the plan in Plan View and upload it.
`PlanMasterControllerTest::_testManualTestPlansLoad` keeps them loadable. Regenerate them with
`test/plans/generate_test_plans.py` after changing the generator.

## Sanitizers and Coverage

```bash
cmake --workflow --preset Linux-sanitizers   # ASan + UBSan + LSan in build/Linux-sanitizers, as CI; needs QT_ROOT_DIR
ctest --preset Linux-sanitizers -R MyTest    # One test after a rebuild
just coverage                                # build/Linux-coverage, Unit then Integration, HTML + XML report
```

`Linux-sanitizers` excludes `NoSanitizer` and turns on leak detection (`QGC_TEST_DETECT_LEAKS`, otherwise `OFF` because
LSan needs `ptrace` permission, which containers and Yama often deny). Coverage runs both phases with the
raised timeouts; flags are in [tools/README.md](../tools/README.md#coverage_reportpy).

CTest sets the enabled sanitizers' `*SAN_OPTIONS` (`halt_on_error=1` plus the generated suppression files) on every test,
replacing any in your shell; run the test binary directly to try other options.

ThreadSanitizer can't be combined with ASan, so it has its own preset and CI job: `cmake --workflow --preset Linux-tsan`.
It doesn't check code started with `QThread::create()`: the thread's function runs inside a `libstdc++` call that the
options above ignore.

Qt, GLib and GStreamer aren't built with TSan, so the tests ignore those libraries' own accesses, and TSan misses their
futex-based locks and cross-thread handoffs. `QtWaitConditionForTsan.cc` and `GLibLocksForTsan.cc` show it the locks
that `QWaitCondition` and GStreamer take. Before suppressing a report (`cmake/modules/Sanitizers.cmake`), check that
what orders its two accesses is something TSan can't see.

## Debugging Test Failures

`QGC_TEST_VERBOSE=1 build/Debug/QGroundControl --unittest:MyTest` enables verbose output. Look for blocking operations
before raising a `TIMEOUT`, for a shared resource when a test fails only in parallel, and for singletons that `cleanup()`
doesn't reset. The end of a suite's output, which CI keeps for passed tests too, names its slowest functions.

- `QSKIP` in `init()` also skips `cleanup()`, which `UnitTest` requires once its `init()` has run: skip before calling
  `UnitTest::init()`, or inside the test function.
- Cache an expensive backend probe behind a `QSKIP` in a member, so each skipping test doesn't pay its timeout
  (`JoystickManagerTest::_multiJoysticksSupported()`).
