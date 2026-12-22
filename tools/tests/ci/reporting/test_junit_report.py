"""Tests for junit_report.py."""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from ci.reporting import junit_report as mod
from common.junit import parse_junit

from ...common.test_junit import QT_FAILURE, TIMEOUT_OUTPUT, junit_xml
from ..compile.test_cmake_helper import BROKEN, FLAKY, STABLE, merged_junit, passed

if TYPE_CHECKING:
    from pathlib import Path

    from syrupy.assertion import SnapshotAssertion


def _write(tmp_path: Path, cases: list[tuple[str, str, float, str, str]], wall: float = 83) -> Path:
    path = tmp_path / "junit-results-linux-coverage-unit.xml"
    path.write_text(junit_xml(cases, wall), encoding="utf-8")
    return path


CASES = [
    ("MissionControllerTest", "failed", 95.2, "Failed", QT_FAILURE),
    ("FTPManagerTest", "failed", 61.5, "Timeout", TIMEOUT_OUTPUT),
    ("ParameterManagerTest", "passed", 48.7, "", ""),
    ("VehicleLinkManagerTest", "passed", 30.0, "", ""),
    ("SerialLinkTest", "skipped", 0, "", ""),
]


def test_summary_matches_snapshot(tmp_path: Path, snapshot: SnapshotAssertion) -> None:
    cases, wall = parse_junit(_write(tmp_path, CASES))
    summary = mod.build_summary(
        "Unit Tests (linux-coverage)", cases, wall, top_n=3, junit="junit.xml"
    )
    assert summary == snapshot


def test_main_writes_summary_and_annotates_failures_and_slow_tests(
    tmp_path: Path,
    gh_summary: Path,
    capsys: pytest.CaptureFixture[str],
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setenv("INPUT_JUNIT_PATH", str(_write(tmp_path, CASES)))
    monkeypatch.setenv("INPUT_TITLE", "Unit Tests (macos)")
    monkeypatch.setenv("INPUT_SLOW_WARNINGS", "true")
    assert mod.main([]) == 0
    summary = gh_summary.read_text(encoding="utf-8")
    assert summary.startswith("### Unit Tests (macos)\n\n| Item | Value |")
    assert "| Result | 2 failed |" in summary
    assert "| Tests | 2 passed, 2 failed, 1 skipped |" in summary
    out = capsys.readouterr().out
    assert (
        "::error title=Test failed%3A MissionControllerTest::FAIL!  : "
        "MissionControllerTest::_testGimbalRecalc() Compared values are not the same%0A"
    ) in out
    assert "::error title=Test failed%3A FTPManagerTest::Timeout%0APASS" in out
    assert "::warning::Slow test (>=60.0s): MissionControllerTest took 95.200s" in out
    assert "::warning::Slow test (>=60.0s): FTPManagerTest took 61.500s" in out
    assert "ParameterManagerTest took" not in out


@pytest.mark.parametrize(
    ("first", "retry", "result", "counts", "errors"),
    [
        ([STABLE, FLAKY], [passed(FLAKY)], "passed, 1 on retry", "2 passed, 0 failed", 0),
        (
            [FLAKY, BROKEN],
            [passed(FLAKY), BROKEN],
            "1 failed, 1 passed on retry",
            "1 passed, 1 failed",
            1,
        ),
    ],
)
def test_summary_names_tests_that_passed_on_retry(
    tmp_path: Path,
    gh_summary: Path,
    capsys: pytest.CaptureFixture[str],
    first: list[tuple[str, str, float, str, str]],
    retry: list[tuple[str, str, float, str, str]],
    result: str,
    counts: str,
    errors: int,
) -> None:
    path = tmp_path / "junit.xml"
    path.write_text(merged_junit(first, retry), encoding="utf-8")
    assert mod.main(["--junit-path", str(path)]) == 0
    summary = gh_summary.read_text(encoding="utf-8")
    assert f"| Result | {result} |" in summary
    assert f"| Tests | {counts}, 0 skipped |" in summary
    assert (
        "**Passed on retry**\n\n- `MissionControllerTest`: `FAIL! : "
        "MissionControllerTest::_testGimbalRecalc() Compared values are not the same`\n"
    ) in summary
    first_failure = summary.split(
        "<details><summary>First failure of the tests that passed on retry</summary>"
    )[1]
    assert "   Actual   (visualItems->count()): 3" in first_failure.split("</details>")[0]
    # A test that passed on retry is not an error; cmake_helper.py annotated it as a warning.
    assert capsys.readouterr().out.count("::error ") == errors


def test_summary_lists_the_functions_that_tests_skipped(tmp_path: Path, gh_summary: Path) -> None:
    output = "SKIP   : ATest::_a(row) No adapter\nTotals: 1 passed, 0 failed, 2 skipped, 0 blacklisted, 1ms\n"
    path = _write(tmp_path, [("ATest", "passed", 1.0, "", output), STABLE])
    assert mod.main(["--junit-path", str(path)]) == 0
    summary = gh_summary.read_text(encoding="utf-8")
    assert "| 2 passed, 0 failed, 0 skipped (and 2 functions in tests that ran) |" in summary
    assert "<details><summary>Skipped test functions (2)</summary>" in summary
    assert "- `ATest`: 2\n  - `_a(row) No adapter`" in summary


def test_failures_are_capped_in_annotations_and_the_list(
    tmp_path: Path, gh_summary: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    path = _write(tmp_path, [(f"T{i:02d}", "failed", 1.0, "Failed", QT_FAILURE) for i in range(25)])
    assert mod.main(["--junit-path", str(path)]) == 0
    assert capsys.readouterr().out.count("::error ") == mod.MAX_ANNOTATIONS
    assert "- …and 5 more" in gh_summary.read_text(encoding="utf-8")


@pytest.mark.parametrize("content", [None, "<testsuite"])
def test_missing_or_unreadable_junit_warns(
    tmp_path: Path, gh_summary: Path, capsys: pytest.CaptureFixture[str], content: str | None
) -> None:
    path = tmp_path / "junit.xml"
    if content is not None:
        path.write_text(content, encoding="utf-8")
    assert mod.main(["--junit-path", str(path), "--title", "Integration Tests"]) == 0
    assert "::warning::Cannot read JUnit report" in capsys.readouterr().out
    summary = gh_summary.read_text(encoding="utf-8")
    assert summary.startswith(
        "### Integration Tests\n\n| Item | Value |\n| --- | --- |\n| Result | no results |"
    )


def test_junit_path_is_required(capsys: pytest.CaptureFixture[str]) -> None:
    assert mod.main([]) == 2
    assert "needs --junit-path" in capsys.readouterr().out
