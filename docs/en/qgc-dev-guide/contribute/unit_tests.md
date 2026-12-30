# Unit Tests

Run the unit and integration tests before submitting a pull request. Cover new functionality by extending the nearest existing suite or adding one under `test/`.

Desktop Debug builds enable `QGC_BUILD_TESTING` by default and compile the application test suites into a separate program, `QGCUnitTests`.
The local `default` preset groups up to six lightweight unit suites in one process.
CTest runs the whole batch when a name filter matches any member. Run the test program directly to isolate a suite.

## Running Tests

Run these commands from the repository root after a Debug build. The path of the test program shown is for Linux.

```sh
just test                                                     # Unit and Integration tests, excluding Flaky and Network (like CI)
just test Unit                                                # Unit tests with the same exclusions
ctest --test-dir build -R ParameterManagerTest                # Tests whose name matches a regex
./build/Debug/QGCUnitTests --unittest:ParameterManagerTest    # Run one test directly, handy when debugging
```

See [Command Line Options](../command_line_options.md) for the other options of the test program.

## Writing Tests

The [testing guide](https://github.com/mavlink/qgroundcontrol/blob/master/test/README.md) in the source tree covers the
test base classes, registering a test with `add_qgc_test_suites()`, labels and timeouts, wait helpers, CI retries, and
running the sanitizer and coverage builds.
