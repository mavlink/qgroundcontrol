# Unit Tests

_QGroundControl_ (QGC) contains a set of unit and integration tests that must pass before a pull request will be accepted. The addition of new complex subsystems to QGC should include a corresponding new unit test to test it.

Tests are compiled into the _QGroundControl_ executable when the `QGC_BUILD_TESTING` CMake option is on, which is the default for Debug builds (including `just configure` and the `*-debug` presets).
Each test is registered with CTest, which runs it in a separate _QGroundControl_ process.

## Running Tests

After a Debug build, from the repository root:

```sh
just test                                                     # Unit and Integration tests, excluding Flaky and Network (like CI)
ctest --test-dir build -R ParameterManagerTest                # Tests whose name matches a regex
./build/Debug/QGroundControl --unittest:ParameterManagerTest  # Run one test directly, handy when debugging
```

See [Command Line Options](../command_line_options.md) for the other test options of the executable.

## Writing Tests

The [testing guide](https://github.com/mavlink/qgroundcontrol/blob/master/test/README.md) in the source tree covers the
test base classes, registering a test with `add_qgc_test_suites()`, labels and timeouts, wait helpers, CI retries, and
running the sanitizer and coverage builds.
