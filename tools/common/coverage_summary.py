"""Typed reading of gcovr JSON coverage summaries (``gcovr --json-summary``)."""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING, Any

from .io import read_json

if TYPE_CHECKING:
    from os import PathLike

__all__ = [
    "COVERAGE_PREFIX",
    "SUMMARY_FILENAME",
    "CoverageSummary",
    "CoverageSummaryError",
    "read_gcovr_summary",
]

# Written next to coverage.xml by the coverage and coverage-report CMake targets.
SUMMARY_FILENAME = "coverage-summary.json"
# Test code, which the report also covers, is nearly always executed and would inflate the percentages.
COVERAGE_PREFIX = "src/"


class CoverageSummaryError(ValueError):
    """Raised when a gcovr summary cannot provide valid metrics."""


@dataclass(frozen=True)
class CoverageSummary:
    """gcovr's metrics of the application, without its tests.

    Percentages have one decimal and are 100.0 only when everything is covered, as gcovr's;
    a metric with no elements reports 0.0, so check the total before showing its percentage.
    Function counts are optional and default to zero when a summary omits them.
    """

    line_percent: float
    line_total: int
    line_covered: int
    branch_percent: float
    branch_total: int
    branch_covered: int
    function_percent: float = 0.0
    function_total: int = 0
    function_covered: int = 0


def _count(summary: dict[str, Any], key: str) -> int:
    value = summary.get(key)
    if isinstance(value, bool) or not isinstance(value, int) or value < 0:
        raise CoverageSummaryError(f"coverage summary {key} must be a non-negative integer")
    return value


def _derived_percent(covered: int, total: int) -> float:
    """gcovr's rounding: one decimal, and 100.0 only when everything is covered."""
    if not total:
        return 0.0
    percent = round(100.0 * covered / total, 1)
    return 99.9 if percent == 100.0 and covered < total else percent


def read_gcovr_summary(path: str | PathLike[str]) -> CoverageSummary:
    """Sum the per-file totals of the application's sources in a gcovr JSON summary report."""
    try:
        summary = read_json(Path(path))
    except (OSError, UnicodeDecodeError, ValueError) as exc:
        raise CoverageSummaryError(f"failed to parse {path}: {exc}") from exc
    files = summary.get("files") if isinstance(summary, dict) else None
    if not isinstance(files, list):
        raise CoverageSummaryError(f"{path} is not a gcovr JSON summary with a list of files")

    counts = dict.fromkeys(
        (
            f"{metric}_{kind}"
            for metric in ("line", "branch", "function")
            for kind in ("total", "covered")
        ),
        0,
    )
    for entry in files:
        if not isinstance(entry, dict) or not str(entry.get("filename", "")).startswith(
            COVERAGE_PREFIX
        ):
            continue
        for key in counts:
            if key in entry or not key.startswith("function_"):
                counts[key] += _count(entry, key)
    for metric in ("line", "branch", "function"):
        if counts[f"{metric}_covered"] > counts[f"{metric}_total"]:
            raise CoverageSummaryError("coverage summary reports more covered than total elements")

    def percent(metric: str) -> float:
        return _derived_percent(counts[f"{metric}_covered"], counts[f"{metric}_total"])

    return CoverageSummary(
        **counts,
        line_percent=percent("line"),
        branch_percent=percent("branch"),
        function_percent=percent("function"),
    )
