"""The coverage-report target's parallel gcovr runs."""

from __future__ import annotations

import json
import sys
from typing import TYPE_CHECKING

import pytest
from gcovr_report import main, split_counters

if TYPE_CHECKING:
    from pathlib import Path

# Reads counter files or parts by listing them, and fails on a counter named "broken". Like gcov, it
# needs the build's relative paths in its working directory and to be alone there.
FAKE_GCOVR = """
import json, sys
from pathlib import Path
args = sys.argv[1:]
if any("broken" in arg for arg in args):
    sys.exit(3)
if "--json" in args:
    work = Path(args[args.index("--object-directory") + 1])
    if not (work / "nested").is_dir() or not (work / "../beside").resolve().is_file():
        sys.exit(4)
    (work / "header.gcov").touch(exist_ok=False)
    names = [Path(arg).name for arg in args if arg.endswith((".gcda", ".gcno"))]
    Path(args[args.index("--json") + 1]).write_text(json.dumps(names))
else:
    parts = [args[i + 1] for i, arg in enumerate(args) if arg == "--add-tracefile"]
    merged = sorted(name for part in parts for name in json.loads(Path(part).read_text()))
    for option in ("--xml", "--json-summary", "--html"):
        if option in args:
            Path(args[args.index(option) + 1]).write_text(json.dumps(merged))
"""


@pytest.fixture
def gcovr(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> list[str]:
    script = tmp_path / "gcovr.py"
    script.write_text(FAKE_GCOVR)
    (tmp_path / "build/nested").mkdir(parents=True)
    (tmp_path / "beside").touch()
    monkeypatch.chdir(tmp_path / "build")
    return ["--", sys.executable, str(script)]


def test_every_report_covers_every_counter_file(tmp_path: Path, gcovr: list[str]) -> None:
    names = [f"file{index}.gcda" for index in range(20)]
    for index, name in enumerate(names):
        (tmp_path / "build/nested" / name).write_bytes(b"x" * index)
        (tmp_path / "build/nested" / name).with_suffix(".gcno").write_bytes(b"x")
    (tmp_path / "build/nested/never_run.gcno").write_bytes(b"x")
    assert main(gcovr) == 0
    for report in ("coverage.xml", "coverage-summary.json", "coverage.html"):
        assert json.loads((tmp_path / "build" / report).read_text()) == sorted(
            [*names, "never_run.gcno"]
        )
    assert not list(tmp_path.rglob("*.gcov")) and not list(tmp_path.glob(".qgc-gcov-*"))


def test_a_failed_part_fails_the_report(tmp_path: Path, gcovr: list[str]) -> None:
    (tmp_path / "build/good.gcda").write_bytes(b"x")
    (tmp_path / "build/broken.gcda").write_bytes(b"x")
    assert main(gcovr) == 3
    assert not (tmp_path / "build/coverage.xml").exists()


def test_missing_counters_fail_the_report(tmp_path: Path, gcovr: list[str]) -> None:
    (tmp_path / "build/never_run.gcno").write_bytes(b"x")
    assert main(gcovr) == 1


def test_counters_are_split_by_size(tmp_path: Path) -> None:
    for name, size in {"a": 60, "b": 30, "c": 20, "d": 10}.items():
        (tmp_path / f"{name}.gcda").write_bytes(b"x" * size)
    groups = split_counters(list(tmp_path.iterdir()), 2)
    assert [[path[-6] for path in group] for group in groups] == [["a"], ["b", "c", "d"]]
