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
from contextlib import ExitStack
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


def find_counters(build_dir: Path) -> list[Path]:
    """Return what gcovr's own search would: each .gcda, and each .gcno with no .gcda of its name.

    Without the .gcno files, code that no test loads would be missing instead of uncovered.
    """
    counters = list(build_dir.rglob("*.gcda"))
    executed = {path.stem for path in counters}
    notes = build_dir.rglob("*.gcno")
    return counters + [path for path in notes if path.stem not in executed]


def split_counters(counters: list[Path], parts: int) -> list[list[str]]:
    """Divide the counter files into at most ``parts`` groups of about equal size."""
    files = sorted(((path.stat().st_size, str(path)) for path in counters), reverse=True)
    groups: list[list[str]] = [[] for _ in range(min(parts, len(files)))]
    sizes = [0] * len(groups)
    for size, path in files:
        smallest = sizes.index(min(sizes))
        groups[smallest].append(path)
        sizes[smallest] += size
    return groups


def make_gcov_directory(build_dir: Path) -> tempfile.TemporaryDirectory[str]:
    """Create a stand-in for the build directory in which one gcovr process can run gcov.

    gcov names its output after the source file alone, so processes sharing a directory replace and
    delete each other's files. It also resolves relative source paths, which ccache's base_dir
    leaves in the counters, from there: hence the build directory's depth and entries.
    """
    directory = tempfile.TemporaryDirectory(prefix=".qgc-gcov-", dir=build_dir.parent)
    for entry in build_dir.iterdir():
        (Path(directory.name) / entry.name).symlink_to(entry)
    return directory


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

    build_dir = args.build_dir.resolve()
    counters = find_counters(build_dir)
    if not any(path.suffix == ".gcda" for path in counters):
        log_error(f"No .gcda files under {build_dir}")
        return 1
    groups = split_counters(counters, min(MAX_PARTS, os.cpu_count() or 1))
    with tempfile.TemporaryDirectory(prefix="qgc-coverage-") as temp, ExitStack() as stack:
        parts = [str(Path(temp) / f"part{index}.json") for index in range(len(groups))]
        directories = [stack.enter_context(make_gcov_directory(build_dir)) for _ in groups]
        code = run_together(
            [
                [*args.gcovr, "--object-directory", directory, "--json", part, *group]
                for directory, part, group in zip(directories, parts, groups, strict=True)
            ]
        )
        if code:
            return code
        merge = [option for part in parts for option in ("--add-tracefile", part)]
        return run_together([[*args.gcovr, *merge, *report] for report in REPORTS])


if __name__ == "__main__":
    raise SystemExit(main())
