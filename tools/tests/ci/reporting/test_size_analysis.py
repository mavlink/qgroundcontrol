"""Tests for size_analysis.py."""

from __future__ import annotations

import subprocess
from typing import TYPE_CHECKING
from unittest.mock import patch

from ci.reporting.size_analysis import BinaryAnalyzer

if TYPE_CHECKING:
    from pathlib import Path


def test_binary_analyzer_requires_existing_file(tmp_path: Path) -> None:
    missing = tmp_path / "missing.bin"
    try:
        BinaryAnalyzer(missing)
        raise AssertionError("Expected FileNotFoundError")
    except FileNotFoundError:
        pass


def test_get_binary_size(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"abcd")
    analyzer = BinaryAnalyzer(binary)
    assert analyzer.get_binary_size() == 4


def test_get_symbol_count_success(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"abcd")
    analyzer = BinaryAnalyzer(binary)

    with patch(
        "ci.reporting.size_analysis.subprocess.run",
        return_value=subprocess.CompletedProcess(
            args=["nm"], returncode=0, stdout="a\nb\n", stderr=""
        ),
    ):
        assert analyzer.get_symbol_count() == 2


def test_get_symbol_count_failure_returns_zero(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"abcd")
    analyzer = BinaryAnalyzer(binary)

    with patch(
        "ci.reporting.size_analysis.subprocess.run",
        return_value=subprocess.CompletedProcess(
            args=["nm"], returncode=1, stdout="", stderr="err"
        ),
    ):
        assert analyzer.get_symbol_count() == 0


def test_get_section_sizes_unavailable(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"abcd")
    analyzer = BinaryAnalyzer(binary)

    with patch("ci.reporting.size_analysis.subprocess.run", side_effect=FileNotFoundError):
        assert analyzer.get_section_sizes() == "Section sizes unavailable"


NM_OUTPUT = """\
0000000006a3ffb8 fffffffff95c037c r _TLS_MODULE_BASE_
0000000008000000 0000000000000900 b zeroed_buffer
0000000001000000 0000000000000600 T Vehicle::parse(int, QString const&)
0000000002f54c00 0000000000000500 r qt_resource_data
0000000002f55c00 0000000000000300 r qt_resource_data
"""


def test_largest_symbols_are_summed_by_name_and_stored_in_the_file(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"x" * 4096)
    analyzer = BinaryAnalyzer(binary)
    completed = subprocess.CompletedProcess(["nm"], 0, NM_OUTPUT, "")
    with patch("ci.reporting.size_analysis.run_captured", return_value=completed):
        assert analyzer.get_largest_symbols().splitlines() == [
            "      2.0 KB  qt_resource_data (2x)",
            "      1.5 KB  Vehicle::parse(int, QString const&)",
        ]
        assert analyzer.get_largest_symbols(limit=1) == "      2.0 KB  qt_resource_data (2x)"
    with patch("ci.reporting.size_analysis.run_captured", side_effect=FileNotFoundError):
        assert analyzer.get_largest_symbols() == ""


def test_summary_lists_sizes_and_collapses_the_breakdowns(tmp_path: Path) -> None:
    binary = tmp_path / "QGroundControl"
    binary.write_bytes(b"x")
    analyzer = BinaryAnalyzer(binary)
    with (
        patch.object(analyzer, "get_section_sizes", return_value=".text 1000"),
        patch.object(analyzer, "get_largest_symbols", return_value="1.00 KB  main"),
    ):
        summary = analyzer.generate_summary(150 * 1048576, 120 * 1048576, 98765)
    assert summary == (
        "### Binary size\n\n"
        "| Item | Value |\n| --- | --- |\n"
        "| Binary | `QGroundControl` |\n"
        "| Size | 150.00 MB (157,286,400 bytes) |\n"
        "| Stripped | 120.00 MB (125,829,120 bytes) |\n"
        "| Symbols | 98,765 |\n\n"
        "<details><summary>Section sizes</summary>\n\n```\n.text 1000\n```\n\n</details>\n\n"
        "<details><summary>Largest symbols (top 20)</summary>\n\n"
        "```\n1.00 KB  main\n```\n\n</details>\n\n"
    )
