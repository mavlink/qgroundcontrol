# QGroundControl Development Commands
# Install (requires just >=1.48 for `set lazy`):
#   uvx --from rust-just just setup
#   (recommended; also puts just into tools/.venv)
#   brew install just / cargo install just
# `apt install just` on Ubuntu ships 1.21 which is too old.

# Evaluate the shell() assignments only in recipes that use them (`info`).
set lazy

# uv warns about an activated environment that is not its own tools/.venv.
unexport VIRTUAL_ENV

host_os := os()
python := "uv run --frozen --project tools --group scripts python"
build_tool := "uv run --frozen --project tools --group build"
# For recipes that run in docs/.
npm := "uv run --frozen --project ../tools --group docs npm"
# The ruff-check and ruff-format hooks run this ruff, which reads the root ruff.toml.
ruff := "uv run --frozen --project tools --group lint ruff"
qt_version := shell(python + " ./tools/setup/read_config.py --get qt.version")
cmake_min_version := shell(python + " ./tools/setup/read_config.py --get build.cmake_minimum_version")
# Linux builds against the system GStreamer, from gstreamer.version.minimum on; macOS and Windows download the SDK.
gstreamer_key := if host_os =~ "^(macos|windows)$" { "sdk" } else { "minimum" }
gstreamer_version := shell(python + " ./tools/setup/read_config.py --get gstreamer.version." + gstreamer_key)
gstreamer_note := if gstreamer_key == "minimum" { " or later (system)" } else { " (SDK)" }
qt_dir := env_var_or_default("QT_DIR", "")
qt_root_arg := if qt_dir == "" { "" } else { "--qt-root \"" + qt_dir + "\"" }
qt_dir_display := if qt_dir == "" { env_var_or_default("QT_ROOT_DIR", "auto-detected") } else { qt_dir }
build_type := env_var_or_default("BUILD_TYPE", "Debug")
build_preset := if build_type == "Debug" { "default" } else if build_type == "Release" { "default-release" } else if build_type == "RelWithDebInfo" { "default-relwithdebinfo" } else { "default-minsizerel" }
build_dir := if build_preset == "default" { "build" } else { "build" / build_preset }
android_preset := if build_type == "Release" { "Android" } else { "Android-debug" }
# Use all cores by default; override with JOBS=N.
jobs := env_var_or_default("JOBS", num_cpus())
# A test that keeps a CPU busy takes two CTest slots, the others one.
test_slots := env_var_or_default("JOBS", shell(python + " -c \"import os; print(2 * os.cpu_count())\""))
app_path := if host_os == "windows" { build_dir / build_type / "QGroundControl.exe" } else if host_os == "macos" { build_dir / build_type / "QGroundControl.app" / "Contents" / "MacOS" / "QGroundControl" } else { build_dir / build_type / "QGroundControl" }

# Default: show available commands
default:
    @just --list --unsorted

# ─────────────────────────────────────────────────────────────────────────────
# Setup
# ─────────────────────────────────────────────────────────────────────────────

# Install what building needs on the current host
deps:
    {{ python }} ./tools/setup/install_dependencies {{ if host_os == "linux" { "--category build" } else { "" } }}

# Install the Qt version build-config.json pins into ~/Qt unless configure already finds it (pass --dry-run to preview)
qt *ARGS:
    {{ build_tool }} python ./tools/setup/install_qt.py local {{ qt_root_arg }} {{ ARGS }}

# Install the pinned Android SDK, NDK and JDK into .cache/android, and Qt for one ABI beside the desktop Qt
[unix]
android-deps ABI="arm64-v8a": qt
    {{ build_tool }} python ./tools/setup/install_android.py --abi {{ ABI }} {{ qt_root_arg }}

# Install VS Code workspace defaults without overwriting local settings
vscode:
    {{ python }} ./tools/setup/setup_vscode.py

# ─────────────────────────────────────────────────────────────────────────────
# Build
# ─────────────────────────────────────────────────────────────────────────────

# Configure CMake build
configure:
    {{ build_tool }} python ./tools/configure.py --preset {{ build_preset }} {{ qt_root_arg }}

# Build the project
build:
    {{ build_tool }} cmake --build --preset {{ build_preset }} --parallel {{ jobs }}

# Configure and build Release
release:
    {{ build_tool }} python ./tools/configure.py --preset default-release {{ qt_root_arg }}
    {{ build_tool }} cmake --build --preset default-release --parallel {{ jobs }}

# Configure and build the APK with what android-deps installed (BUILD_TYPE=Release for a Release build)
[unix]
android:
    . .cache/android/env.sh && {{ build_tool }} cmake --preset {{ android_preset }}
    . .cache/android/env.sh && {{ build_tool }} cmake --build --preset {{ android_preset }} --parallel {{ jobs }}

# Clean build directory (forwards to tools/clean.py; pass --cache, --all, --dry-run)
clean *ARGS:
    {{ python }} ./tools/clean.py {{ ARGS }}

# Clean, configure, and build
rebuild: clean configure build

# Full setup: deps, Qt, configure, build
setup: deps qt configure build

# ─────────────────────────────────────────────────────────────────────────────
# Quality
# ─────────────────────────────────────────────────────────────────────────────

# Run application tests (matches CI label filters; override with `LABELS=... EXCLUDE=... JOBS=N just test`)
test labels=env_var_or_default("LABELS", "Unit|Integration") exclude=env_var_or_default("EXCLUDE", "Flaky|Network"): (_ctest "default" build_dir build_type labels exclude)

# Configure, build and test the optimized build CI tests, in build/Linux-release-tests (takes the arguments of `test`)
[linux]
test-release labels=env_var_or_default("LABELS", "Unit|Integration") exclude=env_var_or_default("EXCLUDE", "Flaky|Network"): && (_ctest "Linux-release-tests" "build/Linux-release-tests" "Release" labels exclude)
    {{ build_tool }} python ./tools/configure.py --preset Linux-release-tests {{ qt_root_arg }}
    {{ build_tool }} cmake --build --preset Linux-release-tests --parallel {{ jobs }}

_ctest preset dir config labels exclude:
    {{ build_tool }} cmake -DCOST_FILE={{ dir }}/Testing/Temporary/QGCTestCosts-{{ config }}.txt -P cmake/RecentTestCosts.cmake
    {{ build_tool }} ctest --preset {{ preset }} --test-dir {{ dir }} --build-config {{ config }} --parallel {{ test_slots }} --overwrite CostDataFile=Testing/Temporary/QGCTestCosts-{{ config }}.txt --no-tests=error -L "{{ labels }}" -LE "{{ exclude }}"

# Run many copies of one test suite at once to surface races (e.g. `just stress PlanGeoMapUITest --rounds 8`)
stress NAME *ARGS:
    {{ build_tool }} python ./tools/stress_test.py {{ NAME }} --build-dir {{ build_dir }} --build-config {{ build_type }} {{ ARGS }}

# Run pre-commit hooks on all files with prek (pass hook ids and `--hook-stage manual` for manual hooks)
lint *ARGS:
    uv run --frozen --project tools --group precommit prek run --all-files {{ ARGS }}

# Lint English docs with only the docs hooks (every page; pass --changed for branch changes)
lint-docs *ARGS:
    uv run --frozen --project tools --group precommit python ./tools/pre_commit.py --docs {{ ARGS }}

# Check clang-format on lines changed since the default branch (no changes)
format:
    uv run --frozen --project tools --group lint python ./tools/analyze.py --tool clang-format

# Apply clang-format to lines changed since the default branch
format-fix:
    uv run --frozen --project tools --group lint python ./tools/analyze.py --tool clang-format --fix

# Apply ruff's lint fixes and formatting (whole tree, or the given paths), then report what is left
format-fix-python *ARGS:
    {{ ruff }} check --force-exclude --fix-only {{ ARGS }}
    {{ ruff }} format --force-exclude {{ ARGS }}
    {{ ruff }} check --force-exclude {{ ARGS }}

# Run static analysis
analyze:
    {{ python }} ./tools/analyze.py

# Generate coverage report
coverage:
    {{ build_tool }} python ./tools/coverage_report.py

# Run the Python tooling tests CI runs, in parallel and random order (pass pytest options, e.g. --randomly-seed=N)
test-python *ARGS:
    uv run --frozen --project tools --group test --group terrain --group simulation --group release pytest -q -n auto tools/tests {{ ARGS }}

# Run lint + Python + application tests
check: lint test-python test

# ─────────────────────────────────────────────────────────────────────────────
# Run & Deploy
# ─────────────────────────────────────────────────────────────────────────────

# Launch QGroundControl
run:
    "{{ app_path }}"

# Build documentation, with the locked Node.js
[working-directory: 'docs']
docs:
    [ node_modules/.package-lock.json -nt package-lock.json ] || {{ npm }} ci
    {{ npm }} run docs:build

# Build using Docker (Ubuntu)
docker:
    {{ python }} deploy/docker/run_docker.py build ubuntu

# Run a recipe in the Dev Container image, such as `just container test`; its build is in .cache/container/build
[linux]
[positional-arguments]
container *ARGS:
    {{ python }} deploy/docker/run_docker.py just "$@"

# ─────────────────────────────────────────────────────────────────────────────
# Utilities
# ─────────────────────────────────────────────────────────────────────────────

# Show build configuration
info:
    @echo "Qt version:  {{ qt_version }}"
    @echo "Qt dir:      {{ qt_dir_display }}"
    @echo "CMake min:   {{ cmake_min_version }}"
    @echo "GStreamer:   {{ gstreamer_version }}{{ gstreamer_note }}"
    @echo "Build type:  {{ build_type }}"
    @echo "Build dir:   {{ build_dir }}"
    @echo "Jobs:        {{ jobs }}"

# Check dependency versions
check-deps:
    {{ python }} ./tools/check_deps.py

# Check the configured GStreamer minor line for a newer common SDK patch
check-gstreamer:
    {{ python }} ./tools/check_deps.py --gstreamer

# Pin a GStreamer SDK release: its version and package checksums in build-config.json
update-gstreamer VERSION:
    {{ python }} ./tools/update_gstreamer.py {{ VERSION }}

# Pin a tool release in build-config.json: its SHA-256 digests, and its version when given
update-tool NAME VERSION="":
    {{ python }} ./tools/update_tool.py {{ NAME }} {{ VERSION }}

# Update translation sources (pass --check to only report tr() calls lupdate rejects)
translations *ARGS:
    {{ python }} ./tools/translations/qgc_lupdate.py {{ ARGS }}

# Clean build, caches, generated files, and node_modules
distclean:
    {{ python }} ./tools/clean.py --all

# Validate schema and cross-field build settings
validate-configs:
    uv run --frozen --project tools --group lint python tools/validate_configs.py

# Print draft release notes for a vX.Y.Z tag (an untagged version drafts the commits since the last release)
release-notes TAG:
    uv run --frozen --project tools --group release python tools/ci/publish/release_notes.py "{{ TAG }}"

# Lint QML with generated module type information (requires a build)
lint-qml-build:
    {{ python }} tools/analyze.py --tool qmllint --qml-build --all --advisory
