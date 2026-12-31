# Command Line Options

You can start _QGroundControl_ with command line options. These are used to enable logging and simulate different host environments for testing.

## Starting QGroundControl with Options

You will need to open a command prompt or terminal, change directory to where the _QGroundControl_ executable is stored, and then run it. This is shown below for each platform (using the `--logging:full --log-output` options):

Windows Command Prompt (_QGroundControl_ is a GUI application with no console window, so redirect stderr to a file to capture the output):

```sh
cd "%ProgramFiles%\QGroundControl\bin"
QGroundControl --logging:full --log-output > "%USERPROFILE%\qgc_log.txt" 2>&1
```

macOS Terminal app (**Applications/Utilities**):

```sh
cd /Applications/QGroundControl.app/Contents/MacOS
./QGroundControl --logging:full --log-output
```

Linux Terminal:

```sh
./QGroundControl-<arch>.AppImage --logging:full --log-output
```

Options take their value either after a colon (`--logging:full`) or as the next argument (`--logging full`).
Run with `--help` to list the options available in your build.

## Options

The options/command line arguments are listed in the table below.

| Option                                                    | Description                                                                                                                       |
| --------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| `--help`, `--version`                                     | Prints the available options or the version, then exits.                                                                          |
| `--clear-settings`                                        | Clears the app settings (reverts _QGroundControl_ back to default settings).                                                      |
| `--clear-cache`                                           | Clears the cached parameter and airframe data.                                                                                    |
| `--logging:full`                                          | Turns on full logging. See [Console Logging](../qgc-user-guide/troubleshooting/console_logging.md#logging-from-the-command-line). |
| `--logging:Comms.LinkManager,FactSystem.ParameterManager` | Turns on the specified comma separated logging categories. A category prefix such as `Comms` also turns on its sub-categories.    |
| `--log-output`                                            | Writes log messages to stderr (the terminal on macOS/Linux).                                                                      |
| `--system-id:id`                                          | Sets the MAVLink system ID used by _QGroundControl_.                                                                              |
| `--simple-boot-test`                                      | Initializes the application subsystems and exits (a quick startup check).                                                         |
| `--fake-mobile`                                           | (Desktop only) Simulates running on a mobile device.                                                                              |
| `--allow-multiple`                                        | (Desktop only) Allows more than one instance of _QGroundControl_ to run at a time.                                                |
| `--swrast`                                                | (Windows and macOS only) Forces software rendering. Video decodes in software too, unless a decoder is selected in settings.      |
| `--no-windows-assert-ui`                                  | (Windows only) Disables the assert dialog boxes.                                                                                  |
| `--gst-debug=rtspsrc:5`, `--gst-debug-level=4`            | (Builds with GStreamer) GStreamer's own options, such as these two, go to GStreamer. Give a value after `=`, in one argument.     |

### Debugging Plugins, QML Imports and Connections

Qt reads two environment variables when _QGroundControl_ starts:

- `QT_DEBUG_PLUGINS=1` shows each plugin Qt looks for and why one doesn't load.
- `QML_IMPORT_TRACE=1` shows where Qt looks for each QML import.

For UDP and TCP connections, use `--logging:Comms.UDPLink,Comms.TCPLink`. For example, on Linux or macOS:

```sh
QT_DEBUG_PLUGINS=1 ./QGroundControl --log-output
./QGroundControl --logging:Comms.UDPLink,Comms.TCPLink --log-output
```

### Unit Test Options

These are options of the test program, `QGCUnitTests`, which is built with `QGC_BUILD_TESTING` (on by default in Debug builds). See [Unit Tests](contribute/unit_tests.md).

| Option                         | Description                                                                                      |
| ------------------------------ | ------------------------------------------------------------------------------------------------ |
| `--unittest:name`              | Runs the named suite. A bare `--unittest` runs all suites except those marked standalone.        |
| `--unittest-stress:count`      | Repeats unit tests `count` times (`count > 0`). Combine with `--unittest:name` to select a test. |
| `--unittest-output:file`       | Writes JUnit XML per suite, adding the suite name and any shard number before `.xml`.            |
| `--unittest-shard:index/count` | Runs shard `index` of `count` (1-based). A function and its data rows always run together.       |
| `--label:labels`               | Matches any listed label with `--list-tests` or bare `--unittest`, e.g. `--label:Unit,Vehicle`.  |
| `--list-tests`                 | Lists the registered tests (combine with `--label` to filter) and exits.                         |
| `--onscreen`                   | Shows test windows on screen instead of running offscreen.                                       |

- `--unittest:ParameterManagerTest --unittest-stress:20` runs the suite up to 20 times, stopping on failure.
- `--unittest:name::function` runs one test function, and `--unittest:name::function:row` one of its data rows.
- `--unittest:ScheduledTaskTest --unittest-output:results.xml` writes `results-ScheduledTaskTest.xml`.
