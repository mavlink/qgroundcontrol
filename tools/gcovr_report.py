#!/usr/bin/env python3
"""Write the coverage reports with several gcovr processes at once.

gcovr's own ``-j`` does not shorten a run: it parses gcov's output, and writes the reports, on one
core. This reads the counters in parts and then writes the reports side by side. The
``coverage-report`` CMake target (``cmake/modules/Coverage.cmake``) runs it in the build directory.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import tempfile
from pathlib import Path

import _bootstrap as _bootstrap
from common.logging import log_error

# Each part takes about 0.5 GB on QGC's debug build.
MAX_PARTS = 8
# Codecov reads the Cobertura XML; QGC scripts read gcovr's computed totals from the JSON summary.
REPORTS = (
    (
        "--xml",
        "coverage.xml",
        "--json-summary",
        "coverage-summary.json",
        "--json-summary-pretty",
        "--print-summary",
    ),
    ("--html", "coverage.html", "--html-details"),
)


def split_counters(build_dir: Path, parts: int) -> list[list[str]]:
    """Divide the build's .gcda files into at most ``parts`` groups of about equal size."""
    files = sorted(
        ((path.stat().st_size, str(path)) for path in build_dir.rglob("*.gcda")), reverse=True
    )
    groups: list[list[str]] = [[] for _ in range(min(parts, len(files)))]
    sizes = [0] * len(groups)
    for size, path in files:
        smallest = sizes.index(min(sizes))
        groups[smallest].append(path)
        sizes[smallest] += size
    return groups


def run_together(commands: list[list[str]]) -> int:
    """Run the commands at the same time and return the first failure's exit code, or 0."""
    processes = [subprocess.Popen(command) for command in commands]
    return next((code for code in [process.wait() for process in processes] if code), 0)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Write the coverage reports with several gcovr processes."
    )
    parser.add_argument("--build-dir", type=Path, default=Path.cwd())
    parser.add_argument("gcovr", nargs="+", help="gcovr and its options, after --")
    args = parser.parse_args(argv)

    groups = split_counters(args.build_dir, min(MAX_PARTS, os.cpu_count() or 1))
    if not groups:
        log_error(f"No .gcda files under {args.build_dir}")
        return 1
    with tempfile.TemporaryDirectory(prefix="qgc-coverage-") as temp:
        parts = [str(Path(temp) / f"part{index}.json") for index in range(len(groups))]
        code = run_together(
            [
                [*args.gcovr, "--object-directory", str(args.build_dir), "--json", part, *group]
                for part, group in zip(parts, groups, strict=True)
            ]
        )
        if code:
            return code
        merge = [option for part in parts for option in ("--add-tracefile", part)]
        return run_together([[*args.gcovr, *merge, *report] for report in REPORTS])


if __name__ == "__main__":
    raise SystemExit(main())
