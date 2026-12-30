# QGroundControl Tools

Development tools, scripts, and configuration for QGroundControl: the full reference for every `just`
recipe and standalone script. [AGENTS.md](../AGENTS.md) has the day-to-day workflow.

## Quick Start

Install [uv](https://docs.astral.sh/uv/getting-started/installation/), then the locked `dev` Python
profile, which includes `just`, into `tools/.venv`:

```bash
uvx --from rust-just just setup   # First time: deps + Qt + configure + build
. tools/.venv/bin/activate        # PowerShell: . tools/.venv/Scripts/Activate.ps1

just             # List all recipes
just build       # Incremental build
just check       # lint + Python tooling tests + application tests; run before declaring done
```

A separately installed `just` (`brew install just`, `cargo install just`) must be 1.48 or newer for the
justfile's `set lazy`; Ubuntu's `apt install just` is too old.

## Directory Structure

```text
tools/
├── _bootstrap.py            # Import bootstrap for entry scripts (tools/ on sys.path, CI debug hooks)
├── analyze.py               # Static analysis and formatting (clang-format, clang-tidy, clazy, cppcheck, qmllint, qmlformat)
├── build_profile.py         # Summarize Ninja and Clang time-trace build hotspots
├── check_deps.py            # Check for outdated dependencies
├── check_incremental_build.py # Check that an incremental build does only the work a change needs
├── ci_script_index.py       # Generate the CI script index in ci/README.md from module docstrings
├── ci_timing.py             # CI job, queue and step times and cache hit rates over recent runs
├── clean.py                 # Clean build artifacts and caches
├── configure.py             # CMake configuration wrapper
├── coverage_report.py       # Code coverage reports
├── gcovr_report.py          # Runs gcovr in parallel for the coverage-report target
├── link_launcher.py         # Linker launcher that reports each link (CMake option QGC_LINK_REPORT)
├── moccache_launcher.py     # moccache entry point: the CMake AUTOMOC launcher and the stats/trim CLI
├── pre_commit.py            # Pre-commit runner with CI summaries
├── stress_test.py           # Run many isolated copies of a test at once to surface races (Linux)
├── terrain_tiles.py         # Terrarium elevation tiles from Copernicus GLO-30 (GeoMap)
├── update_gstreamer.py      # Pin a GStreamer SDK release (versions and package checksums) in build-config.json
├── update_px4_metadata.py   # Refresh the bundled PX4 airframe and parameter metadata
├── update_tool.py           # Set or check the tool versions and digests pinned in build-config.json
├── validate_cmake_presets.py # CMake presets against the locked cmake package's schema (hook)
├── validate_configs.py      # Cross-field checks for build-config.json and link exceptions
├── pyproject.toml, uv.lock  # Locked Python tooling groups
├── analyzers/               # analyze.py backends and QGC-specific analyzers
├── ci/                      # GitHub Actions entrypoints, grouped by CI concern
├── coding-style/            # Code style examples
├── common/                  # Shared Python utilities
├── configs/                 # Tool configuration files
│   ├── ccache.conf          # ccache configuration
│   ├── cliff.toml           # git-cliff release-notes sections (just release-notes)
│   ├── cmake-format.yaml   # cmake-format and cmake-lint settings
│   ├── cppcheck.h          # Macros that cppcheck cannot parse without a definition
│   ├── Doxyfile             # Doxygen API docs, run from the repository root
│   ├── editorconfig-checker.json # editorconfig-checker exclusions and relaxed checks
│   ├── gersemirc.yaml       # gersemi CMake formatter trial (manual hook)
│   ├── include-order.toml   # Order of the src/ folders, and the includes that break it (hook)
│   ├── lychee.toml          # Link checker settings and dated URL exceptions
│   ├── trufflehog-exclude.txt # Paths the trufflehog pre-commit hook skips
│   ├── typos.toml           # Spell checker words and exclusions
│   ├── vale.ini             # Vale prose linter (manual hook)
│   ├── yamlfmt.yaml         # yamlfmt YAML formatter trial (manual hook)
│   └── yamllint.yml         # YAML lint rules
├── debuggers/               # Debugger formatters, profiling, Android memory capture, Valgrind suppressions
├── generators/              # Code generation (MAVLink enums, config/settings QML)
├── moccache/                # Content-addressed cache for Qt moc and qmlcachegen
├── qgc_tools/               # Shared policy: Python environment, configure presets, Docker variants
├── setup/                   # Environment setup scripts
├── simulation/              # Vehicle simulators
├── terrain/                 # Terrain tile generation package (see terrain_tiles.py)
├── tests/                   # pytest suite, in folders that mirror tools/ (plus ci/contracts/ and deploy/)
└── translations/            # Translation tools (lupdate, JSON extraction, pseudo-localization)
```

## Just Command Reference

Recipes are defined in [`../justfile`](../justfile). `BUILD_TYPE` (default `Debug`), `JOBS` (default: all
cores), and `QT_DIR` override the build recipes.

### Setup

| Recipe                    | Description                                                               |
| ------------------------- | ------------------------------------------------------------------------- |
| `just deps`               | Install what building needs on this host (uses sudo on Linux)             |
| `just qt [ARGS]`          | Install the configured Qt into `~/Qt` unless found; `--dry-run` previews  |
| `just android-deps [ABI]` | Install the pinned Android SDK, NDK, JDK and Qt kit (Linux x86_64, macOS) |
| `just vscode`             | Install missing VS Code workspace files from tracked templates            |

### Build

| Recipe              | Description                                                    |
| ------------------- | -------------------------------------------------------------- |
| `just configure`    | Configure with the `default*` CMake preset for the build type  |
| `just build`        | Incremental build                                              |
| `just release`      | Configure and build Release (testing disabled)                 |
| `just android`      | Configure and build the APK with what `android-deps` installed |
| `just clean [ARGS]` | Clean the build directory ([clean.py](#cleanpy) flags)         |
| `just rebuild`      | `clean` + `configure` + `build`                                |
| `just setup`        | `deps` + `qt` + `configure` + `build`                          |

### Quality

| Recipe                          | Description                                                              |
| ------------------------------- | ------------------------------------------------------------------------ |
| `just test`                     | CTest, labels `Unit`/`Integration`, excluding `Flaky`/`Network`          |
| `just test-release`             | Build and test the Release build CI tests, `Linux-release-tests` (Linux) |
| `just stress NAME [ARGS]`       | Many isolated copies of one CTest suite at once, to find races (Linux)   |
| `just test-python [ARGS]`       | Python tooling tests with CI's dependency groups, parallel, random order |
| `just lint [ARGS]`              | prek hooks on all files; `ARGS` select hooks or stages                   |
| `just lint-docs [ARGS]`         | Docs hooks on English pages; `--changed` for branch changes only         |
| `just format`                   | Check clang-format on lines changed since the default branch             |
| `just format-fix`               | Apply clang-format to those lines                                        |
| `just format-fix-python [ARGS]` | Apply Ruff fixes and formatting (also Python blocks in Markdown)         |
| `just analyze`                  | [analyze.py](#analyzepy) (clang-tidy on changed files)                   |
| `just coverage`                 | Coverage build, tests, and [report](#coverage_reportpy)                  |
| `just check`                    | `lint` + `test-python` + `test`                                          |

`just test` takes label filters from `LABELS`/`EXCLUDE` or positional arguments
(`just test "Slow" "Network"`); see [Running Tests](../test/README.md#running-tests).

### Run & Deploy

| Recipe                  | Description                                           |
| ----------------------- | ----------------------------------------------------- |
| `just run`              | Launch the built `QGroundControl` binary              |
| `just docs`             | Build the VitePress docs site with the locked Node.js |
| `just docker`           | Build the `ubuntu` Docker variant                     |
| `just container [ARGS]` | Run a recipe in the Dev Container image (Linux)       |

### Utilities

| Recipe                          | Description                                                              |
| ------------------------------- | ------------------------------------------------------------------------ |
| `just info`                     | Print Qt, CMake, and GStreamer versions and build settings               |
| `just check-deps`               | Check dependency and tool versions ([check_deps.py](#check_depspy))      |
| `just check-gstreamer`          | Find the latest GStreamer patch common to all SDK platforms              |
| `just update-gstreamer VERSION` | Pin a GStreamer SDK release ([update_gstreamer.py](#update_gstreamerpy)) |
| `just update-tool NAME`         | Pin a tool release and its digests ([update_tool.py](#update_toolpy))    |
| `just translations [--check]`   | Update [translation sources](translations/README.md)                     |
| `just distclean`                | Clean build, caches, generated files, and `node_modules/`                |
| `just validate-configs`         | Check [build settings](#centralized-configuration) and link exceptions   |
| `just release-notes TAG`        | Draft [release notes](#release-notes) for a `vX.Y.Z` tag                 |
| `just lint-qml-build`           | qmllint all QML against the build's type information (needs a build)     |

## Direct Script Usage

Use the scripts directly for flags a recipe doesn't expose; `--help` lists them. Run from the repository
root with `tools/.venv` activated, or prefix with `uv run --frozen --project tools --group dev`.

`tools/configure.py` (behind `just configure`) needs the Qt kit's `qt-cmake`. It takes it from `--qt-root`
(`QT_DIR` for `just`), `QT_ROOT_DIR`, or a standard Qt install, the pinned version before the newest (`~/Qt`,
then `/opt/Qt` on Linux or `/Applications/Qt` on macOS; `C:/Qt`, then `~/Qt` on Windows). Use `--no-qt-cmake`
only with an explicit target toolchain, as Android CI does. It configures into the preset's `binaryDir`, where
`cmake --build --preset` and `ctest --preset` look; `-B` overrides it. An existing build directory keeps the
CMake that last configured it, because another one runs most build steps again. New local builds in linked Git
worktrees share the main checkout's `.cache/CPM` and `.cache/ccache` unless you set `CPM_SOURCE_CACHE` or
`CCACHE_DIR`. A fresh configure reuses the
compiler checks of earlier ones from `.cache/configure-checks` until a system package, dependency, or
`/usr/local` changes; pass `-- -DQGC_CHECK_RESULT_CACHE_DIR=` to run them all. Presets are described in
[cmake/README.md](../cmake/README.md); put machine-local paths in `CMakeUserPresets.json`.

## Development Scripts

### analyze.py

Static analysis and formatting; underlies `just format`, `format-fix`, `analyze`, and `lint-qml-build`.

```bash
python tools/analyze.py                             # clang-tidy on changed files
python tools/analyze.py --all                       # All files
python tools/analyze.py src/Vehicle/                # A directory or file
python tools/analyze.py --tool clang-format --fix   # Format changed lines
python tools/analyze.py --tool clang-tidy --fix src/Vehicle/   # Apply clang-tidy fixes (refused in CI)
python tools/analyze.py --tool clang-tidy --tool clazy --cache-dir .cache/analysis-results
```

Other `--tool` values: `cppcheck` (needs no build), `qmllint`, `qmlformat` (check only),
`vehicle-null-check`, `qt-translate-noop-check`.

- **File selection:** without paths or `--all`, files changed since the merge base with the default branch
  (or `PR_BASE_SHA`), including uncommitted and untracked ones; with no usable base, every file.
- **clang-format** then checks only changed lines (new files in full), unlike the whole-file pre-commit
  hook. `--all` or explicit paths check whole files.
- **clang-tidy and Clazy** run in the Code Analysis workflow, not as pre-commit hooks. They read
  `compile_commands.json` from `--build-dir` (default `build`) and need generated headers, not a full
  build. Configure Ninja with `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, `CMAKE_DISABLE_PRECOMPILE_HEADERS=ON`,
  `CMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF`, `CMAKE_GLOBAL_AUTOGEN_TARGET=ON`, and `QGC_UNITY_BUILD=OFF`, then
  `cmake --build <dir> --target qgc-analysis-headers` (IWYU also needs `autogen`).
- **CI's toolchain:** `tools/setup/install_analysis_tools.py` installs it (without IWYU); then
  `source .cache/analysis-tools/env.sh`.
- **QML:** `--tool qmllint --qml-build` checks against `<build-dir>/qml` after a build, so it also reports
  missing imports, properties, and types.

Output files, profiling, and fix behavior are in [analyzers/README.md](analyzers/README.md); CI sharding
and caching in the [Code Analysis notes](../.github/ci-notes/platforms.md#code-analysis).

### pre_commit.py

Runs the [`.pre-commit-config.yaml`](../.pre-commit-config.yaml) hooks with
[prek](https://github.com/j178/prek) and CI-style summaries.

```bash
python tools/pre_commit.py --changed                       # Files changed vs PR_BASE_SHA or the default branch
python tools/pre_commit.py --changed --category required   # Or required-wip, optional
python tools/pre_commit.py --changed --hook ruff           # Only this hook (repeatable)
python tools/pre_commit.py --install                       # Install the pre-commit and commit-msg hooks
```

- The Ruff and clang-format hooks only report. Fix with `just format-fix-python` or `just format-fix`;
  the latter formats changed lines only, so for whole files run
  `uv run --frozen --project tools --group lint python tools/analyzers/clang_format.py --fix FILE...`.
- The required, WIP, and optional categories run as separate CI workflows; maintainers decide whether WIP
  and optional findings need action.
- A change to a linter's configuration or locked version rechecks everything it governs.
- Manual-stage hooks need `--hook-stage manual`, for example `just lint gersemi --hook-stage manual`. They
  include Vale, the Renovate and Packer validators, and the report-only formatter trials `gersemi`,
  `yamlfmt`, and `qmlformat`. TruffleHog is manual-only until its verification behavior is reviewed.
- The `qmllint` and `qmlformat` hooks use `QT_ROOT_DIR`, then the pinned Qt in its standard install location, then `PATH`.
- `pre-commit` accepts the same configuration and is kept as a fallback runner for one release.
- CI's prek cache and `--prepare-cache` are described in the
  [workflow notes](../.github/ci-notes/platforms.md#lint-docs-and-security-workflows).

### clean.py

Underlies `just clean` (build directory) and `just distclean` (`--all`).

```bash
python tools/clean.py --cache     # Only repo-local caches: .cache (ccache, clangd index), tools/.cache, legacy .ccache
python tools/clean.py --dry-run   # Show what would be removed
```

`--all` also removes `node_modules/`, generated files, and Python bytecode outside virtual environments.

### build_profile.py

Reports the slowest Ninja edges and rebuild churn, and the most expensive headers, templates, and
functions from Clang time traces.

```bash
python tools/build_profile.py -B build
```

For the trace sections, configure with `-DQGC_TIME_TRACE=ON` and rebuild first. Task totals overlap
because commands run in parallel; they are not elapsed time. The Build Profile workflow runs
this on pull requests, and Build Results shows the totals and most expensive headers.
Clang 18 and older charge header times to the wrong header; use a newer one.

### check_incremental_build.py

Fails if Ninja does needless work after no change, after a configure that changes only its messages, or after an edit
to one source file. It edits the file and puts it back.

```bash
python tools/check_incremental_build.py                                      # build/, two default source files
python tools/check_incremental_build.py --source src/Comms/LinkManager.cc    # Another file
python tools/check_incremental_build.py -B build --compare build/no-ffmpeg   # Compile commands that differ
```

The Build Profile workflow runs it. Unity builds are not supported, because they compile several files as one.

### moccache/

Content-addressed cache for Qt's moc and qmlcachegen, used through generated launchers while the `QGC_USE_MOCCACHE`
CMake option is ON (default). Misses fall through to the real tool. Stats and trim commands run through
`python tools/moccache_launcher.py`. Cache key, environment variables, and commands:
[Build Caching](../docs/en/qgc-dev-guide/getting_started/index.md#build-caching).

### coverage_report.py

Behind `just coverage`: builds the `Linux-coverage` preset in `build/Linux-coverage/` (`-b` overrides), runs
the Unit then Integration tests (excluding `Flaky`/`Network`), and writes `coverage.xml` (Codecov),
`coverage-summary.json`, and `coverage.html`. Needs `gcovr` (in `dev`).

```bash
python tools/coverage_report.py --report   # Report from existing data only
python tools/coverage_report.py --open     # Full run, then open the HTML
python tools/coverage_report.py --clean    # Delete the coverage build directory
```

- Reporting fails without `.gcda` counters, so it can't publish zero coverage.
- ccache older than 4.10 (Ubuntu 24.04 ships 4.9.1) can't cache these compiles.
- A build configured with `-DQGC_ENABLE_COVERAGE=ON` also has the targets `coverage` (Unit tests only,
  then report), `coverage-report`, and `coverage-clean`.

### check_deps.py

```bash
python tools/check_deps.py               # All dependencies
python tools/check_deps.py --qt          # Qt only
python tools/check_deps.py --gstreamer   # Latest patch common to all SDK platforms
```

### update_gstreamer.py

`just update-gstreamer 1.28.9` sets `gstreamer.version.sdk` and the SHA-256 of the release's packages in
`.github/build-config.json`, and writes nothing unless upstream has every package. Review the diff like any
pin: configure holds SDK downloads to these checksums, and `mirror-gstreamer.yml` copies the packages to S3
once the change reaches `master`.

### update_tool.py

`just update-tool grype 0.124.0` sets a pin's version and the SHA-256 digests published for it in
`.github/build-config.json`. Without a version it writes the digests of the pinned one: run that on a Renovate
pull request, which changes only the version. `python tools/update_tool.py --check` compares every pin, as the
Dependency Review workflow does when one changes.

### API documentation (Doxygen)

```bash
doxygen tools/configs/Doxyfile   # From the repository root; HTML in docs/api/html/
```

Needs `doxygen` (`graphviz` for diagrams). The Doxygen workflow builds it weekly, and on pull requests only
when the Doxyfile or workflow changes, because warnings don't fail the build. It is published at
<https://mavlink.github.io/qgroundcontrol/api/>.

### Release notes

Release tags are created and pushed by hand.

```bash
just release-notes v5.1.5   # The notes release.yml drafts for this tag
just release-notes v5.2.0   # Not tagged yet: commits since the last release reachable from HEAD
```

git-cliff groups Conventional Commit subjects as configured in `configs/cliff.toml`.

### ci_script_index.py

Regenerates the [CI script index](ci/README.md#script-index). Run it after adding, moving, or redescribing a
CI script, or changing what runs it; the Python tests run `--check`.

```bash
python tools/ci_script_index.py
```

### ci_timing.py

Reports CI job, queue and step times, and with `--caches` the cache hit rates, over recent runs. Needs an
authenticated `gh`.

```bash
python tools/ci_timing.py -w windows.yml --branch master --event push --caches
```

### PX4 metadata

`update_px4_metadata.py` refreshes the bundled PX4 airframe (`AirframeFactMetaData.xml`) and parameter
(`PX4ParameterFactMetaData.json`) metadata from artifacts.px4.io, replacing neither unless both downloads
are valid. `px4-metadata.yml` runs it daily and opens a pull request on changes.

## Setup Scripts

Scripts in `setup/` configure development environments, reading versions from `.github/build-config.json`.
They need only the standard library, so they run before `tools/.venv` has any packages:

```bash
uv run --frozen --project tools python tools/setup/install_dependencies --platform debian
uv run --frozen --project tools python tools/setup/read_config.py --get qt.version
```

`install_dependencies` is a package directory; without `--platform` it detects the host.

| Script                                    | Platform              | Description                                                            |
| ----------------------------------------- | --------------------- | ---------------------------------------------------------------------- |
| `install_dependencies --platform debian`  | Linux (Debian/Ubuntu) | Build dependencies via apt                                             |
| `install_dependencies --platform fedora`  | Linux (Fedora/RHEL)   | Build dependencies via dnf                                             |
| `install_dependencies --platform arch`    | Linux (Arch)          | Build dependencies via pacman                                          |
| `install_dependencies --platform macos`   | macOS                 | CMake, Ninja, `just` and ccache into `tools/.venv`                     |
| `install_dependencies --platform windows` | Windows               | ccache into `tools/.venv`, or as Admin `--msvc`, `--nsis`, `--vulkan`  |
| `install_uv.py`                           | Linux, macOS          | Install the required uv release when `uv` is not on `PATH`             |
| `install_python.py`                       | All                   | Install locked [Python tool groups](#python-environment)               |
| `install_qt.py`                           | All                   | Install [Qt](#qt-installer)                                            |
| `setup_vscode.py`                         | All                   | Install missing VS Code workspace files                                |
| `read_config.py`                          | All                   | Read `.github/build-config.json`                                       |
| `build_gstreamer.py`                      | All                   | [Build GStreamer from source](#building-gstreamer) (optional)          |
| `build_android_openssl.py`                | Android               | Cross-compile OpenSSL for one ABI; configure runs it when needed       |
| `build_clazy.py`                          | Linux                 | Build CI's pinned Clazy (`--prefix .cache/clazy`, then add its `bin/`) |
| `install_analysis_tools.py`               | Debian 13+/Ubuntu 24+ | Install CI's analysis LLVM, clang-tidy, and Clazy                      |
| `install_ccache.py`                       | All                   | Install the ccache release pinned in `build-config.json`               |

For `install_dependencies` on Linux:

- `--category build`, which `just deps` uses, leaves out the packaging and debugging tools.
- `--category` limits the install (`core`, `qt`, `gstreamer`, `sdl`, `audio`, `misc`). On Debian, `android`
  adds the JDK for Gradle to `core`, and `gstreamer_build` and `gstreamer_build_android` hold what
  `build_gstreamer.py` needs; neither is in the full set.
- `--list` and `--print-packages` show packages without installing.
- A local run also syncs the `build` Python group (CMake, Ninja, `just`) into `tools/.venv`.

On macOS and Windows it installs no GStreamer: CMake downloads the SDK at configure time
([details](../src/VideoManager/GStreamer/README.md#macos--windows--ios)).

### Building GStreamer

Needed on Linux where the distribution's GStreamer is older than `gstreamer.version.minimum` in `build-config.json`
(Ubuntu 22.04, Debian 12), and for a minimal, debug, or patched GStreamer. `build_gstreamer.py` builds into `--prefix`
(default `<work-dir>/gst-<platform>-<arch>`); configure QGC with that as `-DGStreamer_ROOT_DIR`.

```bash
# Linux
uv run --frozen --project tools python tools/setup/install_dependencies --platform debian --category gstreamer_build
uv run --frozen --project tools python tools/setup/build_gstreamer.py --platform linux --work-dir ~/gst

# Android, one ABI
uv run --frozen --project tools python tools/setup/install_dependencies --platform debian --category gstreamer_build_android
uv run --frozen --project tools python tools/setup/build_gstreamer.py --platform android --arch x86_64 --work-dir ~/gst
```

**Linux, macOS, Windows** (Meson):

- The build is minimal: the `gstreamer.plugins` in `build-config.json`, the libraries QGC links,
  `gst-plugin-scanner`, the command-line tools, and the `videotestsrc` and `mpegtsmux` plugins that
  MockLink's video server and the tests need. Its FFmpeg has no GPL parts and only the codecs in
  `FFMPEG_FEATURES` (`setup/gstreamer/config.py`).
- Linux links the system's libraries, so VA decoders find the system's drivers.
- macOS and Windows build dependencies into the prefix. macOS `--arch universal` (default) merges x86_64
  and arm64.
- Only the Linux build has been run (1.28.9, x86_64, Ubuntu 24.04); macOS and Windows have not. Its video
  tests skip what the build omits, such as H.265 encoding (GPL `x265enc`).

**Android, iOS** ([Cerbero](https://gitlab.freedesktop.org/gstreamer/cerbero)):

- `--arch universal` (default) builds every Android ABI, or the iOS device plus simulator. iOS needs a Mac
  with Xcode; `--simulator` builds the simulator alone.
- **The script replaces `--prefix`**, so it refuses one holding anything but an earlier build's SDK.
  Sources and packages stay in `--work-dir`.
- A build takes hours and tens of gigabytes, installs system packages with `sudo`, and runs only on Linux
  distributions Cerbero knows (not Linux Mint 22.3, for one).
- No Cerbero build has been run through the script, and its iOS steps are untested.

### Qt installer

`install_qt.py local` (`just qt`) installs the configured Qt version and modules for the host's desktop kit
into `~/Qt`. It installs nothing when configure already finds that version, or when `QT_ROOT_DIR` or
`--qt-root` selects another. To install a different kit, set `--outdir`; the default `./.qt` is not searched
by configure:

```bash
uv run --frozen --project tools --group build python tools/setup/install_qt.py install \
    --from-config --host linux --arch linux_gcc_64 --outdir ~/Qt
```

CI uses the `plan` and `ensure` subcommands. `--installer` or `QGC_QT_INSTALLER` picks the tool:

- `qgc` (default): the standard-library package `setup/qt_installer/`. It verifies every archive against
  download.qt.io's SHA-256 sums, whichever mirror served it. It extracts with `cmake -E tar`, taking CMake
  from `PATH`, else from the `build` group.
- `aqt`: aqtinstall from the locked `qt` group, the fallback.

Both produce the same tree apart from install paths in patched text files (check with
`install_qt.py compare`), except that Android on a Windows host pairs with the `msvc2022_64` host Qt under
`qgc`; builds pass `QT_HOST_PATH` either way. Neither installs addon dependencies missing from `--modules`
(for example `qtquick3d` needs `qtquicktimeline`); they only report them.

## Python Environment

Dependency groups are defined in `tools/pyproject.toml`: `scripts`, `precommit`, `test`, `qt`, `coverage`,
`cmake`, `docs`, `build`, `dev` (default), `lint`, `terrain`, `simulation`, `release`, and `all`.
`install_python.py --list-groups` prints their packages.

- `dev` composes the build, Qt, lint, test, release, and simulation groups. `terrain` is left out because
  rasterio has wheels only for macOS 15+, glibc 2.28+, and Windows, and otherwise builds against GDAL.
- Tests for release notes, terrain, and the mock vehicle skip without their groups; `just test-python`
  includes them.
- `tools/.python-version` names the one Python the tools run on; uv downloads it if needed, so uv is the only
  prerequisite. A host `python3` used directly must be at least that version.
- `[tool.uv] required-version` in `pyproject.toml` is the single uv version; older uv refuses the project
  (`uv self update`).
- Installs are `uv sync --frozen --inexact` from `tools/uv.lock`, so a smaller group keeps what is already
  installed; `--replace` removes it. `--check` validates without installing.
- CMake creates `tools/.venv` with the `scripts` group when missing and repairs one that fails `--check`
  (`QGC_AUTO_PYTHON_VENV`).
- For an image-owned environment, set `QGC_TOOLS_PROJECT` (directory with `pyproject.toml` and `uv.lock`)
  and `QGC_PYTHON_ENV`. Docker uses `/opt/qgc-tools`, `/opt/qgc-venv`, and uv's Python in
  `/opt/qgc-python` (`UV_PYTHON_INSTALL_DIR`) so the non-root build user can run it.

[`common/`](common/README.md) holds low-level utilities and [`qgc_tools/`](qgc_tools/README.md) shared
repository policy. Entry points are `tools/*.py` and the scripts in `setup/`, `ci/`, and `deploy/`.
Import-linter enforces the layering: `ci` is on top, and `setup`, `analyzers`, `generators`, `terrain`, and
`translations` must not import each other.

## Python Script Conventions

New and edited scripts follow one shape:

- **Entry:** scripts in subdirectories insert `tools/` into `sys.path`, then `import _bootstrap as _bootstrap`
  ([Bootstrapping Imports](common/README.md#bootstrapping-imports)). Library modules leave `sys.path` alone.
- **Main:** define `main(argv: list[str] | None = None) -> int` and end with `raise SystemExit(main())`, so
  tests can call `main([...])`.
- **Output:** `common.logging` locally; in CI, `common.gh_actions` for annotations, step outputs, and
  summaries. Build job-summary sections with `common.markdown.summary_section` and `common.format`.
- **Subprocesses and network:** `common.proc` (including `require_tools` and `wait_until`), `common.net`,
  and `common.gh_actions.gh()` for GitHub.
- **Files:** `common.paths` (`REPO_ROOT`, `TOOLS_DIR`) rather than `parents[N]`, and `common.io` for JSON.

## Debugging Tools

### debuggers/profile.py

```bash
python tools/debuggers/profile.py                 # CPU profile with perf
python tools/debuggers/profile.py --memcheck      # Or --callgrind, --massif (valgrind), --heaptrack
python tools/debuggers/profile.py --sanitize      # ASan/UBSan build in build/sanitize/, then run
python tools/debuggers/profile.py --config Debug -- --logging:full   # Pass application arguments
```

### debuggers/android_mem_capture.py

Samples an Android app's memory over adb into a CSV, for soak tests and before/after comparisons. It follows
process restarts; Enter drops a phase marker (POSIX terminals only).

```bash
python tools/debuggers/android_mem_capture.py --label soak --duration 30m    # Without --duration, until Ctrl+C
python tools/debuggers/android_mem_capture.py --compare run-a.csv run-b.csv  # Start/peak/end and trend
```

### Debugger formatters and suppressions

- [`debuggers/gdb-pretty-printers/`](debuggers/gdb-pretty-printers/README.md): GDB printers for Qt 6 types.
- `debuggers/qt6.natvis`: Visual Studio visualizers for Qt 6 types. Add it to your project's Natvis files,
  or name it in `visualizerFile` of a VS Code `cppvsdbg` launch configuration.
- `debuggers/valgrind.supp`: Valgrind suppressions for `profile.py` and CTest memcheck.

## Other Tool Areas

| Area | Contents |
| --- | --- |
| [ci/](ci/README.md) | GitHub Actions entry points; tests in `tests/ci/`. See also the [CI overview](../.github/ci-overview.md) |
| [analyzers/](analyzers/README.md) | `analyze.py` backends and the `activeVehicle()` null-check and `QT_TRANSLATE_NOOP` checks |
| [simulation/](simulation/README.md) | Mock vehicle, ArduPilot and PX4 SITL helpers, mock NTRIP caster and GNSS receiver, RTK loopback, virtual RC transmitter |
| [translations/](translations/README.md) | `lupdate`, JSON string extraction, pseudo-localization, placeholder check |
| [terrain/](terrain/README.md) | `terrain_tiles.py`: elevation tiles for GeoMap (needs the `terrain` group) |
| [generators/settings_qml/](generators/settings_qml/README.md) | JSON schema for QML pages CMake generates |
| [coding-style/](coding-style/README.md) | Worked examples of [CODING_STYLE.md](../CODING_STYLE.md) |

## VS Code Integration

`just vscode` copies the tracked `.vscode/*.default.json` templates (settings, tasks, launch) to any missing
local files without overwriting. Install the recommended extensions from `.vscode/extensions.json`.

## Centralized Configuration

Versions and build settings live in `.github/build-config.json`, read by scripts and CMake so local builds
and CI match. [`build-config.schema.json`](../.github/build-config.schema.json) defines every key.

- Read a value by dotted path: `read_config.py --get qt.version`, or
  `common.build_config.get_build_config_value()` in Python.
- CI uses `read_config.py --github-output <path>...`; names derive from the path (`android.ndk_full_version`
  → env `ANDROID_NDK_FULL_VERSION`, output `android_ndk_full_version`).
- Run `just validate-configs` after changing build versions, schemas, or link exceptions.
- Link exceptions in `configs/lychee.toml` are exact URLs with a review deadline. Docs builds check English
  internal links without exceptions; the all-locale build allows a fixed list in
  `docs/.vitepress/config.mjs`.
- `configs/ccache.conf` is used by CMake unless `CCACHE_CONFIGPATH` is set; export that variable to use it
  outside a build.
- Pin updates: [dependency notes](../.github/ci-notes/dependencies.md) and
  [CI overview](../.github/ci-overview.md#bump-a-pinned-tool).
