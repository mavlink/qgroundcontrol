# CMake Development Guide

This directory contains QGroundControl's reusable build modules, platform configuration, package
assembly, dependency finders, and pure-CMake regression tests. The root `CMakeLists.txt` remains the
entry point for normal builds.

## Layout

| Path | Purpose |
| --- | --- |
| `*.cmake` | Build options (`CustomOptions.cmake`), shared helpers (`Helpers.cmake`), the compiler, moc, rcc and qmlcachegen launchers (`Launchers.cmake`), and test registration (`QGCTest.cmake`) |
| `*.in` | Template configured into the build directory: `CTestCustom.cmake.in` (test and output filters) |
| `GStreamer/` | GStreamer discovery, download, validation, installation, and pure-CMake tests |
| `install/` | Runtime deployment and package assembly |
| `modules/` | Reusable project modules and dependency helpers |
| `platform/` | Android, Apple, Linux, and Windows configuration |
| `presets/` | Platform configure, build, test, package, and workflow presets |
| `tests/` | Configure-time contracts for shared CMake helpers |

## Conventions

- Add `include_guard(GLOBAL)` to reusable modules that define functions, macros, options, or global
  state.
- Prefix project-owned functions, macros, targets, and cache variables with `qgc` or `QGC`.
- Validate required and unknown arguments in public helper functions. Fail during configure rather
  than allowing a misspelled option to be ignored.
- Prefer target-scoped properties and commands over directory-global compile or link flags.
- Account for single- and multi-config generators. Custom test targets should pass their active
  configuration to CTest.
- Keep host and target paths distinct in cross-builds, especially for Android and iOS.
- In GStreamer modules with repeated basenames, include the intended file by absolute path.
- When changing an existing file, format only the edited region. Whole-file formatting is reserved
  for new files or an explicit formatting task.
- The lint hooks run cmakelang 0.6.13, which predates `return(PROPAGATE)` and `file(ARCHIVE_EXTRACT)`. Silence its
  findings on those with a `# cmake-lint: disable=` line in the function; no other comment is needed.

`cmake/modules/CPM.cmake` is vendored. Do not modify or reformat it as part of project CMake
maintenance; the pre-commit CMake hooks intentionally exclude it.

Versions and digests of what the build downloads belong in [`.github/build-config.json`](../.github/build-config.json),
read with `qgc_config_read()` (`modules/BuildConfigReader.cmake`); only the C++ libraries that `CPMAddPackage` fetches
are pinned at their call. Give a cache variable such a default with `qgc_set_config_default()`
(`modules/CacheDefault.cmake`): with `set(... CACHE)`, an existing build directory would keep the old value. Besides Qt,
the Android toolchain and GStreamer, the file pins:

- `android.openssl_version` and `android.openssl_sha256`: the OpenSSL release `modules/AndroidOpenSSL.cmake` builds
  from source for the APK.
- `appimage.linuxdeploy` and `appimage.appimagetool`: the release tag and per-processor SHA-256 of each tool
  `install/CreateAppImage.cmake` downloads.

ArduPilot's parameter metadata has no releases, so `src/FirmwarePlugin/APM/CMakeLists.txt` pins a commit of its `main`
branch. `qgc_git_sparse_checkout()` (`modules/GitSparseCheckout.cmake`) fetches that commit alone and checks out only
the parameter definitions, into a directory of the CPM source cache named for the commit.

Renovate proposes updates for all of these; which wait for approval and which need digests added by hand is described in
the [dependency notes](../.github/ci-notes/dependencies.md#renovate), and
adding a C++ dependency in the [CI overview](../.github/ci-overview.md#add-a-c-dependency). CI keys its CPM source
cache on every CMake file that declares a dependency and on `modules/GitSparseCheckout.cmake`
([caching notes](../.github/ci-notes/caching.md#cpm-and-gstreamer-sdk-caches)).

Use `qgc_add_module(SOURCES ...)` to add a directory to `QGCCore`. It also applies project policy to local targets
once Qt has created their resources. In other directories that define compiled targets, call `qgc_configure_local_targets()`
after declaring them. The top level handles the root of a custom overlay.

In the standard build, the autogen step (moc) of a project target does not wait for the libraries the target links
(`qgc_configure_target()` sets `AUTOGEN_ORIGIN_DEPENDS OFF`), so the libraries' moc steps and compiles start together.
The core and its programs wait for `qgc-analysis-headers`. The MAVLink, communications and FactSystem libraries need only
`mavlink_enums`, which also generates the dialect headers. Add a new generator to `qgc-analysis-headers` when the
core's moc reads its outputs, or to the `AUTOGEN_TARGET_DEPENDS` of the target whose moc does. Custom builds
keep CMake's dependencies because the standard build does not know their generators. The `CMake.AutogenGraph`
test checks every project autogen step.

`qgc_link_core()` links the application and `QGCUnitTests` to the same `QGCCore` library and `QGCAppStartup` objects.
Whole-archive linking preserves the core's QML registration and plugin factories. The startup objects carry the
application entry logic and resources.
`QGC_ENABLE_MOCKLINK` is part of the core's public interface. Keep test definitions, includes and libraries on
the [test targets](../test/README.md#register-in-cmakeliststxt) so changes to tests leave production objects intact.

`QGC_USE_MOCCACHE` (default `ON`) routes AUTOMOC through a generated `<build>/moccache-launcher`, which runs
`tools/moccache_launcher.py` to import [`tools/moccache/`](../tools/README.md#moccache) with cached bytecode.
It runs on the build's Python (`QGC_MOCCACHE_PYTHON`: the tools environment's interpreter, else a `python3` at least
as new as `tools/.python-version`) and, on Windows, needs CMake 3.29; otherwise configure falls back to plain moc.
Configure rewrites the launcher only when its content changes, because AUTOMOC re-runs moc for every target whose
launcher is newer than its output.

`modules/PythonVenv.cmake` points `Python3_EXECUTABLE` at the tools environment (`tools/.venv`, or `QGC_PYTHON_ENV`).
When the environment is missing or fails `install_python.py scripts --check` (which includes an interpreter older than
`requires-python`), it runs the installer through uv, which supplies the Python named in `tools/.python-version`; the
host needs no particular `python3`, and without uv configure downloads the pinned release into `.cache/uv`. `QGC_AUTO_PYTHON_VENV=OFF` turns that off: an existing environment is used
as is, and without one configure looks for a system Python of at least that version.

`QGC_USE_LLD_LINK` (default `OFF`) links MSVC builds with `lld-link` through `CMAKE_LINKER_TYPE` (CMake 3.29+). It
applies only without IPO (single-config Debug or RelWithDebInfo): lld-link cannot link the `/GL` objects of Release
and multi-config builds, which keep `link.exe`. CMake must find `lld-link` when it first detects the compiler (next to
`cl.exe` or on `PATH`: install LLVM, or add `VC\Tools\Llvm\x64\bin` from Visual Studio's "C++ Clang tools"), or take
it from `-DCMAKE_LINKER_LLD=<path>` on a fresh configure; otherwise configure keeps `link.exe`.

`QGC_LINK_REPORT` (default `OFF`, `ON` in the local `default` preset; Ninja and Makefile generators) runs each link through
[`tools/link_launcher.py`](../tools/link_launcher.py), which prints its time, file size and peak memory (not on Windows), and
on Linux and Android the size of the code and data without debug information. Sizes include the change since the last link.
It logs every link to `<build>/link-report.jsonl`, but prints only those of 10 MB or more. With MSVC the log is the only
place to look: CMake hides the output of its successful links, and links incremental builds twice. Turning it on or off
relinks the programs.

`QGC_USE_RELEASE_QT` (default `OFF`) links MSVC Debug builds to the release Qt and C++ runtime, as Debug builds on
other platforms do. QGC's own code stays a Debug build; Qt's internal assertions and the debug runtime's heap and
iterator checks are lost. Change it only on a fresh configure.

Run the CMake lint hooks on the files you change:

```bash
prek run cmake-format --files path/to/file.cmake
prek run cmake-lint --files path/to/file.cmake
```

`cmake-format` and `cmake-lint` use the 180-column limit in [`tools/configs/cmake-format.yaml`](../tools/configs/cmake-format.yaml).
The optional `gersemi` formatter also uses 180 columns, configured in
[`tools/configs/gersemirc.yaml`](../tools/configs/gersemirc.yaml).

The manual-stage `gersemi` hook trials [gersemi](https://github.com/BlankSpruce/gersemi) as a cmakelang
replacement: `prek run gersemi --hook-stage manual --files path/to/file.cmake` prints the diff it would apply
(configured by [`tools/configs/gersemirc.yaml`](../tools/configs/gersemirc.yaml)) without rewriting the file.
cmake-format and cmake-lint remain the enforced checks.

## Tests

With tests enabled, `ctest --test-dir build --output-on-failure -L CMake` runs the script and fixture tests of the
shared modules (`tests/`) and of GStreamer (`GStreamer/tests/`, also labelled `GStreamer`).

`QGCTest.cmake` provides `add_qgc_test_suites()` and `add_qgc_test()`
([registering a test](../test/README.md#register-in-cmakeliststxt)), the `check*` targets, and these cache options.
The timeouts and sanitizer behavior are described in [test/README.md](../test/README.md#labels-and-timeouts).

| Option | Default | Purpose |
| --- | --- | --- |
| `QGC_TEST_TIMEOUT_UNIT`, `_INTEGRATION`, `_SLOW`, `_DEFAULT` | 120, 120, 180, 120 | CTest timeouts in seconds; sanitizer, coverage and MSVC Debug builds raise them |
| `QGC_TEST_BATCH_SIZE` | 1 | Maximum lightweight unit suites per process. The local `default` preset sets 6. See [Running Tests](../test/README.md#running-tests). |
| `QGC_TEST_PARALLEL_LEVEL` | 2 × logical cores | CTest slots of the `check*` targets |
| `QGC_TEST_FLAKY_REPEAT` | 3 | `check-flaky` repeat count |
| `QGC_TEST_ONSCREEN` | `OFF` | Run tests on the native display instead of offscreen |
| `QGC_TEST_DETECT_LEAKS` | `OFF` | Let ASan run LSan leak detection, which needs `ptrace` permission |

## GStreamer

`GStreamer/` discovers or downloads the GStreamer SDK and creates the `GStreamer::` targets with one
`pkg_check_modules(IMPORTED_TARGET)` per library, as Qt's `FindGStreamer.cmake` does; Android and iOS link the SDK into
the shared `GStreamer::mobile` library instead of the app. `Acquire.cmake`, `acquire/` and `Packages.cmake` hold
everything that decides a downloaded SDK tree, because CI keys its SDK cache on them. The GStreamer
[README](../src/VideoManager/GStreamer/README.md#build-configuration) describes its modules and configure
options.

`QGC_GST_ENABLE_GPU_PATHS` (ON by default) switches the HwBuffers zero-copy GPU paths: DMABuf, its import under a
Vulkan Qt Quick and GLMemory on Linux, GLMemory on Android, IOSurface on Apple platforms, and Direct3D 11 and 12
together on Windows. `QGC_GST_ENABLE_AHARDWAREBUFFER` (Android, OFF by default) adds the AHardwareBuffer path: no
sink bin can reach it at runtime, and no GStreamer SDK has the header it is written against ("Opt-in AHardwareBuffer
path" in the [GStreamer README](../src/VideoManager/GStreamer/README.md#hwbuffers--gpu-paths)). A path whose
GStreamer pieces configure doesn't find is left out, and a build with none shows video through the CPU only, as
`Linux-custom` does.

## Presets

The root [`CMakePresets.json`](../CMakePresets.json) aggregates the platform definitions in
`presets/`. CI selects one of those configure presets and limits workflow overrides to dynamic
values such as signing credentials, sanitizer selection, and target-specific paths. Keep build
type, generator, testing, coverage, toolchain, and cache defaults in the presets so local and CI
configuration cannot drift.

The root file owns `cmakeMinimumRequired`; included fragments declare only their preset schema
`version`. Every file uses version 8, the newest that the minimum CMake (3.28) reads, and names the
official CMake presets JSON schema in `$schema` (version 8 or later) for editor validation and
completion. Preset build directories stay under `${sourceDir}/build` so separate source
checkouts cannot share or overwrite one another's build trees.

List every configure, build, test, package, and workflow preset with:

```bash
cmake --list-presets=all
```

Each visible configure preset has a same-name build preset and workflow preset. Workflows run tests
only for configurations that set `QGC_BUILD_TESTING=ON`; mobile and ARM64 cross-build debug presets
intentionally keep tests disabled because their target binaries cannot be assumed runnable on the
host. For example:

```bash
cmake --workflow --preset Linux-debug
cmake --workflow --preset Linux-deb
```

On Linux, `just configure` uses Clang for a new Debug build if `clang` and `clang++` are installed. Clang loads
precompiled headers far faster than GCC: a cold build on 24 cores takes about 90 s instead of 165 s, and the build
directory is less than half the size. An existing build directory keeps its compiler; `just rebuild` starts a new one.
`CC=gcc CXX=g++ just configure` chooses GCC. The presets themselves do not choose a compiler, so CI, Release builds and
IDEs use the system's default one, except for `Linux-clang-debug`, which is `Linux-debug` built with Clang.

Clang emits a class's debug info only where its key function is compiled, so types from libraries without debug
symbols (such as Qt without its debug files) can show as incomplete in the debugger; add `-fstandalone-debug` to
`CMAKE_CXX_FLAGS_DEBUG` if that gets in the way.

The hidden `lean-debug` preset uses line-table debug info (`-g1`), which is all gcov and sanitizer stack traces
need, and unity builds of QGC targets (`QGC_UNITY_BUILD=ON`). CI builds with these presets, which inherit it:

- `Linux-coverage` — Debug with tests and `QGC_ENABLE_COVERAGE=ON`, in `build/Linux-coverage`.
- `Linux-sanitizers` — Debug with tests, ASan + UBSan and `QGC_TEST_DETECT_LEAKS=ON`, in `build/Linux-sanitizers`;
  its test preset also excludes `NoSanitizer`. The one preset that builds the optional compression formats
  (`QGC_ENABLE_7ZIP`, `QGC_ENABLE_TAR`, ...), so their tests run in CI. `cmake --workflow --preset Linux-sanitizers`
  reproduces CI's sanitizer job.
- `Linux-tsan` — Debug with tests and ThreadSanitizer, in `build/Linux-tsan`; its test preset also excludes
  `NoSanitizer` and `NoThreadSanitizer`.
- `Linux-custom` — Debug build of `custom-example/` without the video GPU paths; its test preset runs the `Unit` tests without `StockUI`.
- `iOS-simulator` — x86_64 simulator Debug build without tests.

`Linux-release-tests` is a unity Release build with tests, in `build/Linux-release-tests`: CI runs the suite there as
well, optimized and without assertions like the packages. Tests need MockLink (`QGC_ENABLE_MOCKLINK`), which is
otherwise on only in Debug builds.

`macOS-ci-debug` and `Windows-ci-debug` are the unity Debug builds whose tests CI runs on those platforms.

The `just configure` and `just build` recipes use the matching `default*` configure and build
presets for `BUILD_TYPE`. Debug builds in `build/` and the others in `build/default-<type>/`, so switching
does not reconfigure. Only the Debug one has tests; `just test-release` builds and tests `Linux-release-tests`.
`tools/configure.py` selects a configure preset by build type and accepts
an explicit `--preset`, configuring into the preset's `binaryDir` unless `-B` is given. Coverage uses
`Linux-coverage`. Docker uses the platform presets with mounted build-directory overrides;
unsupported build types and its dynamic ARM64 sysroot keep explicit `qt-cmake` configuration.
Multipass and Vagrant both run `deploy/multipass/build_in_vm.py`, which passes the matching `Linux*` preset to
`qt-cmake` with a build-directory override (MinSizeRel has no preset).

| Preset family | Required environment | Notes |
| --- | --- | --- |
| `default*` | A discoverable Qt installation | Generic Ninja build in the source tree |
| `Linux*`, `macOS*`, `Windows*` | `QT_ROOT_DIR` | Qt target installation containing `qt.toolchain.cmake` |
| `Linux-arm64*`, `Windows-arm64*` | `QT_ROOT_DIR`, `QT_HOST_PATH` | Target and host Qt installations for ARM64 or cross-builds |
| `Android*` | `QT_TARGET_ROOT_DIR`, `QT_HOST_PATH`, `ANDROID_NDK`, `ANDROID_MIN_SDK` | Qt for Android plus its matching host Qt and Android toolchain |
| `iOS*` | `QT_ROOT_DIR`, `QT_HOST_PATH` | Qt for iOS plus its matching host Qt |

Package presets exist only for CPack-backed artifacts: Linux `.deb`/`.rpm` packages and Windows
NSIS installers. The normal Linux AppImage and macOS DMG are install-time artifacts, so configure
and build their release workflow and then run `cmake --install <build-dir> --config Release`.
Android APK signing/deployment and iOS IPA assembly remain platform workflow steps rather than CPack
operations.

Use `CMakeUserPresets.json` for machine-local paths or derived presets; it remains ignored by Git
and `tools/clean.py` preserves it.
