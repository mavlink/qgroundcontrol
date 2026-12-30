"""Tests for tools/check_incremental_build.py.

CMake.IncrementalBuild runs it on a small project, with and without needless work to find.
"""

from __future__ import annotations

import json
from typing import TYPE_CHECKING

import check_incremental_build as cli
import pytest
from qgc_tools.incremental_build import BuildFailed, NinjaTree, check_edit

from ._helpers import REPO_ROOT, get_step, get_steps, load_workflow

if TYPE_CHECKING:
    from pathlib import Path


def _tree(
    root: Path, name: str, flags: str = "", files: tuple[str, ...] = ("a.cc", "b.cc")
) -> Path:
    build = root / name
    build.mkdir()
    (build / "CMakeCache.txt").write_text(
        f"CMAKE_GENERATOR:INTERNAL=Ninja\nCMAKE_HOME_DIRECTORY:INTERNAL={root.as_posix()}\n"
    )
    entries = [
        {
            "directory": str(build),
            "command": f"c++ {flags} -I{build}/include -c {root}/{file}",
            "file": f"{root}/{file}",
            "output": f"{build}/{file}.o",
        }
        for file in files
    ]
    (build / "compile_commands.json").write_text(json.dumps(entries))
    return build


def test_default_sources_exist() -> None:
    assert all((REPO_ROOT / source).is_file() for source in cli.DEFAULT_SOURCES)


@pytest.mark.parametrize(
    ("flags", "files", "expected"),
    [
        ("", ("a.cc", "b.cc"), "the same"),
        ("-DX", ("a.cc", "b.cc"), "0 added, 0 removed, 2 changed (a.cc.o, b.cc.o)"),
        ("", ("a.cc", "c.cc"), "1 added, 1 removed, 0 changed (c.cc.o, b.cc.o)"),
    ],
)
def test_compare_ignores_where_the_build_directory_is(
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    flags: str,
    files: tuple[str, ...],
    expected: str,
) -> None:
    before = _tree(tmp_path, "before")
    after = _tree(tmp_path, "after", flags, files)
    assert cli.main(["-B", str(before), "--compare", str(after)]) == 0
    assert capsys.readouterr().out == f"Compile commands: {expected}\n"


def test_a_failed_build_leaves_the_source_as_it_was(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    source = tmp_path / "a.cc"
    source.write_bytes(b"int a;\r\n")
    built: list[bytes] = []

    def build(_tree: NinjaTree) -> tuple[set[str], float]:
        built.append(source.read_bytes())
        if len(built) > 1:
            raise BuildFailed("compile error")
        return set(), 0

    monkeypatch.setattr(NinjaTree, "build", build)
    monkeypatch.setattr(NinjaTree, "dependents", lambda _tree, _outputs: {})
    with pytest.raises(BuildFailed):
        check_edit(NinjaTree(_tree(tmp_path, "build")), source.relative_to(tmp_path))
    assert built[1] != built[0]
    assert source.read_bytes() == built[0]


def test_reports_a_directory_it_cannot_check(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    assert cli.main(["-B", str(tmp_path)]) == 1
    assert "not a configured build directory" in "".join(capsys.readouterr())


def test_workflow_checks_after_uploading_the_profile() -> None:
    steps = get_steps(load_workflow("build-profile.yml"), "profile")
    check = get_step(steps, "Check incremental builds")
    assert "tools/check_incremental_build.py" in check["run"]
    assert steps.index(check) > steps.index(get_step(steps, "Upload profile artifacts"))
