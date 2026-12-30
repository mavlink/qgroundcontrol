"""Tests for tools/link_launcher.py."""

from __future__ import annotations

import json
import subprocess
import sys
from typing import TYPE_CHECKING

import pytest
from link_launcher import measurable, output_path

from ._helpers import TOOLS_DIR

if TYPE_CHECKING:
    from pathlib import Path

pytestmark = pytest.mark.windows

# Stand-in linker: writes SIZE bytes to the file after -o, prints a line and exits with CODE.
LINKER = """import sys
size, code = int(sys.argv[1]), int(sys.argv[2])
open(sys.argv[4], "wb").write(b"x" * size)
print("linker says hello")
sys.exit(code)
"""


def _link(
    tmp_path: Path, size: int = 0, code: int = 0, log: str = "links.jsonl"
) -> subprocess.CompletedProcess[str]:
    linker = tmp_path / "linker.py"
    linker.write_text(LINKER)
    launcher = [sys.executable, str(TOOLS_DIR / "link_launcher.py"), "--log", log, "--"]
    command = [sys.executable, str(linker), str(size), str(code), "-o", "my app"]
    return subprocess.run(
        [*launcher, *command], cwd=tmp_path, capture_output=True, text=True, check=False
    )


def test_reports_and_logs_each_link(tmp_path: Path) -> None:
    first = _link(tmp_path, 1024 * 1024)
    second = _link(tmp_path, 3 * 1024 * 1024)

    assert (first.returncode, second.returncode) == (0, 0)
    hello, line = first.stdout.splitlines()
    assert hello == "linker says hello"
    assert line.startswith("my app: ")
    assert ", 1.00 MB" in line
    assert "since last link" not in line
    assert ", 3.00 MB (+2.00 MB since last link)" in second.stdout
    assert ("peak memory" in line) == (sys.platform != "win32")
    entries = [json.loads(text) for text in (tmp_path / "links.jsonl").read_text().splitlines()]
    assert [(entry["output"], entry["bytes"]) for entry in entries] == [
        ("my app", 1024 * 1024),
        ("my app", 3 * 1024 * 1024),
    ]


def test_failed_link_keeps_its_exit_code_and_is_not_logged(tmp_path: Path) -> None:
    result = _link(tmp_path, code=37)

    assert result.returncode == 37
    assert result.stdout.splitlines() == ["linker says hello"]
    assert not (tmp_path / "links.jsonl").exists()


def test_report_problems_do_not_fail_the_link(tmp_path: Path) -> None:
    (tmp_path / "links.jsonl").write_text('{"output": "my app", "by\n[]\n')
    assert "since last link" not in _link(tmp_path).stdout

    unwritable = _link(tmp_path, log="missing/links.jsonl")
    assert unwritable.returncode == 0
    assert "no report" in unwritable.stderr


def test_missing_linker(tmp_path: Path) -> None:
    result = subprocess.run(
        [sys.executable, str(TOOLS_DIR / "link_launcher.py"), "--log", "x", "--", "no-such-linker"],
        cwd=tmp_path,
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode == 127
    assert "Traceback" not in result.stderr


@pytest.mark.parametrize(
    ("command", "expected"),
    [
        (["c++", "a.o", "-o", "Debug/app", "-lz"], "Debug/app"),
        (["cmake", "-E", "vs_link_exe", "--", "link.exe", "@a.rsp", "/out:Release\\app.exe"], "Release\\app.exe"),
        (["lld-link", "-OUT:app.exe"], "app.exe"),
        (["c++", "--version"], None),
    ],
)  # fmt: skip
def test_output_path(command: list[str], expected: str | None) -> None:
    assert output_path(command) == expected


@pytest.mark.parametrize(
    ("argument", "added"),
    [
        ("-fuse-ld=mold", True),
        ("--ld-path=/usr/bin/ld.mold", True),
        ("-fuse-ld=lld", False),
        ("-lmold", False),
    ],
)
def test_mold_links_in_the_measured_process(argument: str, added: bool) -> None:
    assert ("-Wl,--no-fork" in measurable(["c++", argument])) == added
