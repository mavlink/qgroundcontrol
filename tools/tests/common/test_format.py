"""Tests for tools/common/format.py."""

from __future__ import annotations

import pytest
from common.format import (
    clip,
    format_bytes,
    format_delta_bytes,
    format_duration,
)


def test_format_bytes_one_gb() -> None:
    assert format_bytes(1024 * 1024 * 1024) == "1.00 GB"


def test_format_delta_bytes_negative() -> None:
    assert format_delta_bytes(-3 * 1024 * 1024) == "-3.00 MB"


def test_format_delta_bytes_zero() -> None:
    assert format_delta_bytes(0) == "unchanged"


def test_format_delta_bytes_small_positive() -> None:
    assert format_delta_bytes(1) == "+0.00 MB"


@pytest.mark.parametrize(
    ("seconds", "expected"),
    [
        (None, "n/a"),
        (-1, "n/a"),
        (0.42, "0.4s"),
        (9.94, "9.9s"),
        (42.4, "42s"),
        (59.6, "1m 00s"),
        (185, "3m 05s"),
        (3725, "1h 02m"),
    ],
)
def test_format_duration(seconds: float | None, expected: str) -> None:
    assert format_duration(seconds) == expected


def test_clip_joins_lines_and_shortens() -> None:
    assert clip("a\n  b\tc") == "a b c"
    assert clip("x" * 120) == "x" * 120
    assert clip("x" * 121) == "x" * 119 + "…"
    assert clip(12345, limit=3) == "12…"
