"""Tests for shared gcovr JSON summary parsing."""

from __future__ import annotations

import json
from typing import TYPE_CHECKING

import pytest
from common.coverage_summary import CoverageSummary, CoverageSummaryError, read_gcovr_summary

if TYPE_CHECKING:
    from pathlib import Path


def _file(filename: str, lines: tuple[int, int], branches: tuple[int, int]) -> dict[str, object]:
    return {
        "filename": filename,
        "line_total": lines[1],
        "line_covered": lines[0],
        "line_percent": 0.0,
        "function_total": 1,
        "function_covered": 1,
        "function_percent": 100.0,
        "branch_total": branches[1],
        "branch_covered": branches[0],
        "branch_percent": 0.0,
    }


def _write(path: Path, files: object) -> Path:
    path.write_text(json.dumps({"line_total": 999, "files": files}), encoding="utf-8")
    return path


def test_sums_only_the_application_files(tmp_path) -> None:
    files = [
        _file("src/Vehicle/Vehicle.cc", (2, 3), (1, 4)),
        _file("src/Comms/LinkManager.cc", (1, 1), (0, 0)),
        _file("test/Vehicle/VehicleTest.cc", (50, 50), (5, 5)),
    ]
    report = _write(tmp_path / "coverage-summary.json", files)
    assert read_gcovr_summary(report) == CoverageSummary(75.0, 4, 3, 25.0, 4, 1, 100.0, 2, 2)


VALID_FILE = _file("src/a.cc", (1, 2), (0, 0))


@pytest.mark.parametrize(
    "files",
    [
        None,
        [{key: value for key, value in VALID_FILE.items() if key != "branch_total"}],
        [VALID_FILE | {"line_total": "10"}],
        [VALID_FILE | {"line_total": True}],
        [VALID_FILE | {"line_covered": -1}],
        [VALID_FILE | {"line_covered": 3}],
        [VALID_FILE | {"function_covered": 2}],
    ],
)
def test_rejects_invalid_files(tmp_path, files) -> None:
    report = _write(tmp_path / "coverage-summary.json", files)
    with pytest.raises(CoverageSummaryError):
        read_gcovr_summary(report)


@pytest.mark.parametrize("content", ["{", "[]", "{}"])
def test_rejects_invalid_reports(tmp_path, content: str) -> None:
    report = tmp_path / "coverage-summary.json"
    report.write_text(content, encoding="utf-8")
    with pytest.raises(CoverageSummaryError):
        read_gcovr_summary(report)
