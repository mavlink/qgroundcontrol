"""cppcheck scans all of src/ and reports only the selected files."""

import json
from subprocess import CompletedProcess

import pytest
from analyzers.cppcheck import CppcheckAnalyzer

from .._helpers import REPO_ROOT, write_files


@pytest.fixture
def analyzer(tmp_path, monkeypatch):
    write_files(tmp_path, {"src/a/A.cc": "a\n", "src/a/A.h": "a\n", "src/b/B.cc": "b\n"})
    monkeypatch.setattr("common.proc.shutil.which", lambda _: "/usr/bin/cppcheck")
    return CppcheckAnalyzer(tmp_path, tmp_path)


def test_findings_of_unselected_files_are_left_out(analyzer, tmp_path, monkeypatch):
    calls = []

    def run(command, **kwargs):
        calls.append((command, kwargs))
        repeated = "src/a/A.h:4:2: warning: Not initialized. [uninitMemberVar]\n"
        other = "src/b/B.cc:1:1: warning: Null pointer. [nullPointer]\n"
        return CompletedProcess(command, 0, "", repeated + other + repeated)

    monkeypatch.setattr("analyzers.cppcheck.run_captured", run)
    result = analyzer.run([tmp_path / "src/a/A.cc", tmp_path / "src/a/A.h"])

    ((command, kwargs),) = calls
    assert kwargs["input_text"].split() == ["src/a/A.cc", "src/b/B.cc"]
    assert [arg for arg in command if arg.startswith("-I")] == ["-Isrc/a"]
    assert result.status == "findings"
    assert result.output == "src/a/A.h:4:2: warning: Not initialized. [uninitMemberVar]\n"
    report = json.loads((tmp_path / "cppcheck-diagnostics.json").read_text())
    assert report["diagnostics"] == {"src/a/A.h": [[4, 2, "warning", "uninitMemberVar"]]}
    timings = json.loads((tmp_path / "cppcheck-timings.json").read_text())
    assert timings["files"] == [
        {"file": "src/a/A.cc", "status": "passed"},
        {"file": "src/a/A.h", "status": "findings"},
    ]


def test_a_failed_run_is_an_execution_error(analyzer, tmp_path, monkeypatch):
    monkeypatch.setattr(
        "analyzers.cppcheck.run_captured",
        lambda command, **_: CompletedProcess(command, 1, "cppcheck: error: bad option\n", ""),
    )
    result = analyzer.run([tmp_path / "src/a/A.cc"])
    assert result.status == "error"
    assert result.output == "cppcheck: error: bad option"


def test_no_selected_files_skips_the_scan(analyzer):
    assert analyzer.run([]).status == "skipped"


def test_macro_definitions_exist():
    assert (REPO_ROOT / CppcheckAnalyzer.MACROS).is_file()
