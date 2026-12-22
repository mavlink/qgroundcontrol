"""Tests for tools/stress_test.py."""

from __future__ import annotations

import sys
from typing import TYPE_CHECKING, Any

import pytest
import stress_test
from stress_test import CTest, main, parse_args, parse_tests, run_copy, stress

if TYPE_CHECKING:
    from pathlib import Path


def _entry(name: str, **properties: Any) -> dict[str, Any]:
    return {
        "name": name,
        "command": ["QGroundControl", f"--unittest:{name}"],
        "properties": [{"name": key, "value": value} for key, value in properties.items()],
    }


def _python_test(code: str, **options: Any) -> CTest:
    return CTest("Suite", (sys.executable, "-c", code), **options)


def test_parse_tests_selects_a_suite_with_its_shards() -> None:
    listing = {"tests": [_entry(n) for n in ("Plan", "Plan.1", "Plan.2", "PlanView", "MyPlan")]}
    assert [test.name for test in parse_tests(listing, "Plan")] == ["Plan", "Plan.1", "Plan.2"]
    assert [test.name for test in parse_tests(listing, "Plan.2")] == ["Plan.2"]


def test_parse_tests_applies_environment_changes() -> None:
    entry = _entry(
        "Suite",
        ENVIRONMENT=["BACKEND=software", "RULES=*.debug=false"],
        ENVIRONMENT_MODIFICATION=["BACKEND=unset:", "RHI=set:opengl"],
        TIMEOUT=12.0,
    )
    (test,) = parse_tests({"tests": [entry]}, "Suite")
    assert test.environment == {"RULES": "*.debug=false", "RHI": "opengl"}
    assert test.unset == {"BACKEND"}
    assert test.timeout == 12.0


def test_parse_tests_rejects_an_unknown_environment_change() -> None:
    entry = _entry("Suite", ENVIRONMENT_MODIFICATION=["PATH=path_list_append:/x"])
    with pytest.raises(ValueError, match="path_list_append"):
        parse_tests({"tests": [entry]}, "Suite")


def test_copies_do_not_share_directories(tmp_path: Path) -> None:
    variables = ("HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "TMPDIR")
    # A second copy that shares a directory finds the first one's file
    code = (
        "import os, pathlib\n"
        f"for name in {variables!r}:\n"
        "    (pathlib.Path(os.environ[name]) / 'marker').touch(exist_ok=False)\n"
    )
    assert stress([_python_test(code)], copies=4, rounds=2, output_dir=tmp_path) == []
    assert list(tmp_path.iterdir()) == []


@pytest.mark.parametrize(
    ("code", "timeout", "reason"),
    [
        ("print('FAIL!  : Suite::_case() wrong'); raise SystemExit(1)", 60, "FAIL!  : Suite::"),
        ("raise SystemExit(3)", 60, "exit code 3"),
        ("import time; time.sleep(60)", 0.5, "timed out after 0.5 s"),
    ],
)
def test_failed_copy_keeps_its_log(tmp_path: Path, code: str, timeout: float, reason: str) -> None:
    failure = run_copy(_python_test(code, timeout=timeout), tmp_path / "run")
    assert failure is not None
    assert failure.reason.startswith(reason)
    assert [path.name for path in (tmp_path / "run").iterdir()] == ["output.log"]


@pytest.mark.skipif(sys.platform != "linux", reason="the command runs on Linux only")
@pytest.mark.parametrize(("code", "status"), [("pass", 0), ("raise SystemExit(1)", 1)])
def test_main_reports_the_result(monkeypatch: pytest.MonkeyPatch, code: str, status: int) -> None:
    monkeypatch.setattr(stress_test, "list_tests", lambda *_: [_python_test(code)])
    assert main(["Suite", "--copies", "2", "--rounds", "1"]) == status


@pytest.mark.skipif(sys.platform != "linux", reason="the command runs on Linux only")
def test_main_fails_when_no_test_matches(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(stress_test, "list_tests", lambda *_: [])
    assert main(["Suite"]) == 2


@pytest.mark.parametrize("option", ["--copies", "--rounds"])
def test_parse_args_rejects_a_count_below_one(option: str) -> None:
    with pytest.raises(SystemExit):
        parse_args(["Suite", option, "0"])
