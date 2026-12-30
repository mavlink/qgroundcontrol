#!/usr/bin/env python3
"""Check that an incremental Ninja build does only the work that a change needs.

In a finished build directory, builds again after no change, after a configure that changes only its
messages, and after an edit to one source file, and fails if anything else is built. It undoes the
edits, so the next build compiles the edited files once more.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import _bootstrap as _bootstrap
from common.format import format_duration
from common.gh_actions import write_step_summary
from common.logging import log_error, log_ok
from common.markdown import md_table, summary_section
from qgc_tools.incremental_build import (
    BuildFailed,
    CheckResult,
    NinjaTree,
    check_edit,
    check_reconfigure,
    check_unchanged,
    compare_commands,
)

# One file of a small library and one of the application core.
DEFAULT_SOURCES = (Path("src/Utilities/Format/QGCFormat.cc"), Path("src/Vehicle/Vehicle.cc"))


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "-B",
        "--build-dir",
        default=Path("build"),
        type=Path,
        help="Build directory (default: build)",
    )
    parser.add_argument(
        "--source",
        action="append",
        type=Path,
        help="Source file to edit, relative to the source directory (repeatable)",
    )
    parser.add_argument(
        "--compare",
        type=Path,
        metavar="BUILD_DIR",
        help="Only list the compile commands that differ in another build directory; builds nothing",
    )
    parser.add_argument(
        "--step-summary", action="store_true", help="Also write the GitHub Actions job summary"
    )
    return parser.parse_args(argv)


def summary_table(results: list[CheckResult]) -> str:
    rows = [
        (result.name, format_duration(result.seconds), "; ".join(result.problems) or result.summary)
        for result in results
    ]
    return summary_section(
        "Incremental build", body=md_table(("Change", "Build time", "Result"), rows)
    )


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        tree = NinjaTree(args.build_dir)
        if args.compare:
            changes = compare_commands(tree.commands(), NinjaTree(args.compare).commands())
            print(f"Compile commands: {changes}")
            return 0

        results = [check_unchanged(tree), check_reconfigure(tree)]
        results += [check_edit(tree, source) for source in args.source or DEFAULT_SOURCES]
    except BuildFailed as error:
        log_error(str(error))
        return 1

    for result in results:
        line = f"{result.name} ({format_duration(result.seconds)}): "
        if result.problems:
            log_error(line + "; ".join(result.problems))
        else:
            log_ok(line + result.summary)
    if args.step_summary:
        write_step_summary(summary_table(results))
    return 1 if any(result.problems for result in results) else 0


if __name__ == "__main__":
    raise SystemExit(main())
