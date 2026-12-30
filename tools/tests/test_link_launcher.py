"""Tests for tools/link_launcher.py."""

from __future__ import annotations

import json
import struct
import subprocess
import sys
from typing import TYPE_CHECKING

import pytest
from link_launcher import code_size, measurable, output_path

from ._helpers import TOOLS_DIR

if TYPE_CHECKING:
    from pathlib import Path

pytestmark = pytest.mark.windows

MIB = 1024 * 1024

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
    first = _link(tmp_path, 10 * MIB)
    second = _link(tmp_path, 12 * MIB)

    assert (first.returncode, second.returncode) == (0, 0)
    hello, line = first.stdout.splitlines()
    assert hello == "linker says hello"
    assert line.startswith("my app: ")
    assert ", file 10.00 MB" in line
    assert "MB (" not in line
    assert ", file 12.00 MB (+2.00 MB)" in second.stdout
    assert ("peak memory" in line) == (sys.platform != "win32")
    entries = [json.loads(text) for text in (tmp_path / "links.jsonl").read_text().splitlines()]
    assert [(entry["output"], entry["bytes"]) for entry in entries] == [
        ("my app", 10 * MIB),
        ("my app", 12 * MIB),
    ]


def test_small_programs_are_only_logged(tmp_path: Path) -> None:
    assert _link(tmp_path, 10 * MIB - 1).stdout.splitlines() == ["linker says hello"]
    assert len((tmp_path / "links.jsonl").read_text().splitlines()) == 1


@pytest.mark.parametrize(
    ("ident", "header", "section"),
    [(b"\x7fELF\x02\x01", "<HHIQQQIHHHHHH", "<IIQQQQIIQQ"), (b"\x7fELF\x01\x02", ">HHIIIIIHHHHHH", ">10I")],
)  # fmt: skip
def test_code_size_leaves_out_debug_info(
    tmp_path: Path, ident: bytes, header: str, section: str
) -> None:
    # (type, flags, size) of code, read-only data, zero-initialized data, which has no contents, and debug info.
    sections = [(1, 6, 100), (1, 2, 20), (8, 3, 4000), (1, 0, 50000)]
    offset = 16 + struct.calcsize(header)
    program = tmp_path / "program"
    program.write_bytes(
        ident.ljust(16, b"\0")
        + struct.pack(header, 2, 0, 1, 0, 0, offset, 0, 0, 0, 0, 0, len(sections), 0)
        + b"".join(
            struct.pack(section, 0, kind, flags, 0, 0, size, 0, 0, 0, 0)
            for kind, flags, size in sections
        )
    )
    assert code_size(program) == 120

    program.write_bytes(b"MZ not an ELF file")
    assert code_size(program) is None


def test_truncated_program_does_not_fail_the_link(tmp_path: Path) -> None:
    linker = "import sys; open(sys.argv[2], 'wb').write(b'\\x7fELF')"
    launcher = [sys.executable, str(TOOLS_DIR / "link_launcher.py"), "--log", "x", "--"]
    command = [*launcher, sys.executable, "-c", linker, "-o", "app"]
    result = subprocess.run(command, cwd=tmp_path, capture_output=True, text=True, check=False)
    assert result.returncode == 0
    assert "no report" in result.stderr


def test_failed_link_keeps_its_exit_code_and_is_not_logged(tmp_path: Path) -> None:
    result = _link(tmp_path, code=37)

    assert result.returncode == 37
    assert result.stdout.splitlines() == ["linker says hello"]
    assert not (tmp_path / "links.jsonl").exists()


def test_report_problems_do_not_fail_the_link(tmp_path: Path) -> None:
    (tmp_path / "links.jsonl").write_text('{"output": "my app", "by\n[]\n')
    assert ", file 10.00 MB" in _link(tmp_path, 10 * MIB).stdout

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
