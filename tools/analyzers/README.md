# QGC Static Analyzers

Backends for [`tools/analyze.py`](../analyze.py) and QGC-specific C++ checks. Usage and compiler-analysis
prerequisites are in [tools/README.md](../README.md#analyzepy); CI sharding and caching in the
[CI notes](../../.github/ci-notes/platforms.md#code-analysis).

## Check Policy

[`.clang-tidy`](../../.clang-tidy) enables `bugprone-*`, `clang-analyzer-*`, and `performance-*`: likely
defects and avoidable cost. A few bug classes are errors (`WarningsAsErrors`); the rest are advisory. These
are off because here they report ordinary code:

| Check | Reports |
| --- | --- |
| `bugprone-signed-bitwise` | `1 << n` flag values |
| `bugprone-throwing-static-initialization` | Static Qt objects and logging categories |
| `performance-enum-size` | Enums wider than a byte, including QML and MAVLink ones |
| `clang-analyzer-cplusplus.NewDeleteLeaks` | QObjects that their parent deletes |
| `bugprone-reserved-identifier` | Names with a leading underscore |
| `bugprone-switch-missing-default-case`, `bugprone-unhandled-code-paths` | Switches over the message IDs a class handles |
| `bugprone-branch-clone` | Cases that share a body |
| `bugprone-multi-level-implicit-pointer-conversion` | C calls that take a `void*` |
| `clang-analyzer-optin.core.EnumCastOutOfRange` | Combined flags of a C or Qt enum |
| `clang-analyzer-optin.performance.Padding` | Structs ordered for reading |

`bugprone-easily-swappable-parameters` and `bugprone-exception-escape` are off too.
`bugprone-narrowing-conversions` skips conversions to floating point and from Qt and standard container
sizes. Clazy leaves out `non-pod-global-static` (logging categories) and `no-module-include` (the
`QtQmlIntegration` include).

`cppcheck.py` reports cppcheck's errors and warnings, without `dangerousTypeCast` (C casts), `duplInheritedMember`
(QObject members that hide a base class's), `noCopyConstructor` and `noOperatorEq` (private structs that nothing
copies), and `virtualCallInConstructor`. When it reports `unknownMacro`, define the macro in
[`cppcheck.h`](../configs/cppcheck.h).

Style follows [CODING_STYLE.md](../../CODING_STYLE.md), not clang-tidy. `readability-*`, `modernize-*`,
`cppcoreguidelines-*`, and `misc-include-cleaner` are off; they were 90% of a full scan's 24,187 warnings
(November 2026) and hid the rest. To try other checks on a file:

```bash
clang-tidy -p build --checks='-*,modernize-*' src/Vehicle/Vehicle.cc
```

`analyze.py` reports and fixes headers only in this checkout's `src/`, `test/`, and `tools/`. A plain
`clang-tidy` run also reports dependency headers under directories with those names.

On pull requests, findings on changed lines appear in the Build Results comment, likely bugs also as inline
review comments ([reporting notes](../../.github/ci-notes/reporting.md#build-results)).

## Compiler Analysis Output

clang-tidy and Clazy write to the build directory (cppcheck and `qmllint --qml-build` only the two JSON reports):

| File | Contents |
| --- | --- |
| `<tool>-progress.jsonl` | Per-file duration and status, written as each completes |
| `<tool>-timings.json` | Selection, timing, shard coverage, cache statistics, and per-check costs when profiling |
| `<tool>-diagnostics.json` | Each unique diagnostic once, the commit its line numbers refer to, and on pull requests those on changed lines (`changed`) |
| `<tool>-raw.txt` | Full output of every translation unit |

`--cache-dir` replays results whose tool, configuration, compile command, and preprocessed inputs are
unchanged (it needs `clang-scan-deps`); failures, timeouts, and crashes always rerun.

Per-check profiling is slow, so narrow the path:
`python tools/analyze.py --tool clang-tidy --profile-checks src/LogManager/LogEntryTableModel.cc`
(or the manual workflow's `profile_checks` input with `analyze_all: false`). Profiles are kept in
`clang-tidy-profiles/`.

## clang-tidy Fixes

`analyze.py --tool clang-tidy --fix [PATH...]` exports fixes to `clang-tidy-fixes/*.yaml` in the build
directory and merges them with `clang-apply-replacements` (beside `clang-tidy`, else from `PATH`), so a
header shared by several files is fixed once.

- Fix runs bypass `--cache-dir`, and discard fixes from files that failed to compile.
- Fixes aren't reformatted: run `just format-fix`, review with `git diff`, and rerun without `--fix` for the
  remaining findings.
- Refused when `CI` or `GITHUB_ACTIONS` is set; CI only reports.

## clang-format

The `clang-format` pre-commit hook runs `clang_format.py` and checks each selected file in full
(`--fix` formats). `analyze.py --tool clang-format` can limit checks to changed lines; files under
`tools/coding-style/` are always checked in full.

## QGC Checks

Both run as pre-commit hooks, and take files or directories and `--json`:

```bash
python3 tools/analyzers/vehicle_null_check.py src/
python3 tools/analyzers/qt_translate_noop_check.py src/
```

- `vehicle_null_check.py` (`vehicle-null-check`) flags `activeVehicle()->...` and variables assigned from
  `activeVehicle()` that are dereferenced without a null check. It looks back only 10 lines, so keep the
  check close to the use; comments don't suppress it.
- `qt_translate_noop_check.py` (`qt-translate-noop-check`) flags `QT_TRANSLATE_NOOP`/`QT_TR_NOOP` results
  used as runtime strings. Those macros only mark strings for extraction; translate at the call site with
  `QCoreApplication::translate()` or `tr()`.

## qmlformat Check

`qmlformat.py` runs Qt's `qmlformat` (from `PATH`) with the nearest `.qmlformat.ini` and prints a diff; it
never rewrites files. It backs `analyze.py --tool qmlformat` and the manual-stage `qmlformat` hook. Apply a
result with `qmlformat -i`.

## Adding New Analyzers

1. Add a script in `tools/analyzers/`, bootstrapped like `vehicle_null_check.py`
   ([Bootstrapping Imports](../common/README.md#bootstrapping-imports)).
2. Find files with `common.file_traversal.find_cpp_files()`.
3. For an `analyze.py --tool`, subclass `AnalyzerBase` (`base.py`) and add it to `ANALYZERS` in
   `tools/analyze.py`.
4. For a line-based check, fill `AnalysisResult.findings` and define `main(argv)` as
   `run_line_check_cli(YourAnalyzer, argv)`.
5. Add tests under `tools/tests/analyzers/`, and a hook in `.pre-commit-config.yaml` if appropriate, run through
   `uv run --frozen --project tools --group scripts python` like the others.
