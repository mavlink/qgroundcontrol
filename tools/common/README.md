# QGC Shared Tooling

Small, dependency-light helpers for developer and CI scripts. Import from the defining module;
`common/__init__.py` re-exports nothing, which keeps each script's runtime dependencies visible.

## Module Index

| Module | Purpose |
| ------ | ------- |
| `analysis_diagnostics.py` | analyze.py's `*-diagnostics.json` reports: merging shards, changed lines, bug-class findings |
| `aws.py` | Allowlisted public S3 object checks and uploads |
| `build_config.py` | `.github/build-config.json` lookup, validation, and CI export |
| `build_presets.py` | Build types and configure presets for local, container and VM builds |
| `cmake.py` | CMake cache variable parsing |
| `coverage_summary.py` | Coverage metrics from a gcovr JSON summary |
| `file_traversal.py` | Repository-root discovery and filtered C++ file traversal |
| `format.py` | Human-readable sizes, deltas, counts, durations, percentages, and clipped names |
| `gh_actions.py` | GitHub CLI and API calls, artifact downloads, annotations, step outputs and summaries, CI detection |
| `git.py` | Git commands, default branch, diff bases, and changed line ranges |
| `gstreamer.py` | GStreamer SDK package and mirror URLs and pinned checksums |
| `io.py` | JSON/TOML I/O, checksums, atomic writes, and safe archive extraction |
| `junit.py` | CTest JUnit XML parsing |
| `logging.py` | Color-aware terminal logging |
| `markdown.py` | GitHub Markdown tables, blocks, untrusted-text escaping, and `summary_section` |
| `net.py` | Atomic downloads with optional SHA-256, retrying only transient failures |
| `paths.py` | `TOOLS_DIR` and `REPO_ROOT` |
| `platform.py` | OS and CPU architecture normalization |
| `proc.py` | Captured, tee, and retrying subprocesses, `require_tools`, and `wait_until` |
| `qt.py` | Qt kit discovery for host tools such as `qt-cmake` and `lupdate` |
| `tool_version.py` | External-tool and `uv.lock` version lookup |
| `xml.py` | XML parsing that rejects entity declarations |

Matching tests are in `tools/tests/common/`.

## Bootstrapping Imports

Top-level `tools/*.py` scripts import `common` directly. Entry scripts in subdirectories first insert
`tools/` with one bare statement, which Ruff's import-position rule (E402) accepts:

```python
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))  # tools/ci/<package>/x.py

import _bootstrap as _bootstrap
from common.proc import run_captured
```

`_bootstrap` installs the CI debug hooks; the redundant alias marks the import as intentional. Library
modules without a `__main__` block don't touch `sys.path`. `tools/tests/test_bootstrap.py` enforces this.

CI sparse checkouts include all of `common/`, so a new module needs no workflow edit
([rule](../ci/README.md#shared-code-and-bootstrapping)).

## Adding or Reusing Helpers

Search here first. Add shared code only when it has several consumers or centralizes a correctness boundary
(safe extraction, retries, output encoding, platform normalization).

1. Use the narrowest existing module; create one only for a distinct concern.
2. Defer optional packages to the function that needs them: scripts that run before `setup-python` import
   these modules on the runner's Python (`tools/tests/test_stdlib_only.py`).
3. Add it to the module's `__all__`, if it has one.
4. Add tests under `tools/tests/common/`, then run `just test-python` and `just lint`.
