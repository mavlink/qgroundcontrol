"""Tests for generate_build_results_comment.py.

The scenario builders below also render the example comments for review; refresh the snapshots
with --snapshot-update after an intended layout change.
"""

from __future__ import annotations

import dataclasses
import json
import re
from datetime import UTC, datetime
from typing import TYPE_CHECKING

import pytest
from ci.reporting import generate_build_results_comment as mod
from ci.reporting.generate_build_results_comment import generate_comment

from ..._helpers import load_workflow, write_files
from ...common.test_junit import ASAN_FAILURE, QT_FAILURE, TIMEOUT_OUTPUT, junit_xml
from ..compile.test_cmake_helper import FLAKY, merged_junit, passed

if TYPE_CHECKING:
    from pathlib import Path

    from syrupy.assertion import SnapshotAssertion

NOW = datetime(2026, 2, 17, 12, 0, 0, tzinfo=UTC)
HEAD = "0123456789abcdef0123456789abcdef01234567"
BASE = "a" * 40
# GitHub's merge of HEAD into the base branch, which Code Analysis checks out.
MERGE = "fedcba9876543210fedcba9876543210fedcba98"
RUNS = "https://github.com/mavlink/qgroundcontrol/actions/runs"
MIB = 1024 * 1024
EXPIRES = "2026-02-24T11:00:00Z"


def _passing(
    prefix: str, count: int, seconds: float = 0.5
) -> list[tuple[str, str, float, str, str]]:
    return [(f"{prefix}{index:03d}Test", "passed", seconds, "", "") for index in range(count)]


SLOW = [
    ("MissionControllerTest", "passed", 95.2, "", ""),
    ("VehicleLinkManagerTest", "passed", 61.0, "", ""),
    ("ParameterManagerTest", "passed", 48.7, "", ""),
    ("FTPManagerTest", "passed", 33.1, "", ""),
]


def _job(
    name: str,
    run_id: int,
    job_id: int,
    *,
    conclusion: str = "success",
    seconds: float = 600.0,
    failed_steps: tuple[tuple[str, int], ...] = (),
    runner_lost: dict[str, str] | None = None,
) -> dict[str, object]:
    url = f"{RUNS}/{run_id}/job/{job_id}"
    return {
        "name": name,
        "status": "completed",
        "conclusion": conclusion,
        "url": url,
        "duration_seconds": seconds,
        "failed_steps": [
            {"name": step, "number": number, "url": f"{url}#step:{number}:1"}
            for step, number in failed_steps
        ],
        "runner_lost": runner_lost,
    }


def _workflow(
    name: str,
    state: str,
    run_id: int | None,
    *,
    seconds: float | None = None,
    attempt: int = 1,
    elapsed: float | None = None,
    jobs: tuple[dict[str, object], ...] = (),
) -> dict[str, object]:
    return {
        "name": name,
        "state": state,
        "run_id": str(run_id or ""),
        "url": f"{RUNS}/{run_id}" if run_id else "",
        "run_number": run_id - 9000 if run_id else None,
        "attempt": attempt if run_id else None,
        "duration_seconds": seconds,
        "elapsed_seconds": seconds if elapsed is None else elapsed,
        "jobs": list(jobs),
    }


def _coverage(src: tuple[int, int], test: tuple[int, int] = (9_000, 9_100)) -> str:
    """A gcovr summary of one src/ file and one test/ file, with lines and branches."""

    def entry(filename: str, lines: tuple[int, int]) -> dict[str, object]:
        return {
            "filename": filename,
            "line_covered": lines[0],
            "line_total": lines[1],
            "function_covered": lines[0] // 10,
            "function_total": lines[1] // 10,
            "branch_covered": lines[0] // 2,
            "branch_total": lines[1],
        }

    files = [entry("src/Vehicle/Vehicle.cc", src), entry("test/Vehicle/VehicleTest.cc", test)]
    totals = {
        key: sum(int(file[key]) for file in files)  # type: ignore[call-overload]
        for key in files[0]
        if key != "filename"
    }
    percents = {
        f"{metric}_percent": round(
            100.0 * totals[f"{metric}_covered"] / totals[f"{metric}_total"], 1
        )
        for metric in ("line", "function", "branch")
    }
    return json.dumps({**totals, **percents, "files": files})


def _profile(frontend_s: float, headers: dict[str, tuple[float, int]]) -> str:
    """tools/build_profile.py's JSON, with the paths of a GitHub runner."""
    checkout = "/home/runner/work/qgroundcontrol/qgroundcontrol"
    return json.dumps(
        {
            "compile_time": {"frontend_ms": frontend_s * 1000, "backend_ms": 2_000_000},
            "time_traces": [
                {
                    "path": "/home/runner/work/_temp/build/src/GeoMap/CMakeFiles/GeoMapModule.dir/"
                    "GeoScene.cc.json",
                    "total_ms": 26_700.4,
                    "unity_sources": [],
                },
                {
                    "path": "/home/runner/work/_temp/build/src/Toolbar/CMakeFiles/ToolbarModule.dir/"
                    "Unity/unity_qmlcache_0_cxx.cxx.json",
                    "total_ms": 19_200.0,
                    "unity_sources": [
                        "ToolbarModule_BatteryIndicator_qml.cpp",
                        "ToolbarModule_EscIndicator_qml.cpp",
                    ],
                },
            ],
            "hotspots": {
                "headers": [
                    {"name": f"{checkout}/{path}", "total_ms": seconds * 1000, "count": count}
                    for path, (seconds, count) in headers.items()
                ]
            },
        }
    )


QML_HEADER = ".qt/Qt/6.12.0/gcc_64/include/QtQml/qqmlprivate.h"

RUN_IDS = {"Linux": 9901, "Windows": 9902, "MacOS": 9903, "Android": 9904, "iOS": 9907}


def _sizes(head: str, sizes: list[tuple[str, str, int]], runs: list[dict[str, object]]) -> str:
    return json.dumps(
        {
            "head_sha": head,
            "runs": runs,
            "artifacts": [
                {
                    "name": name,
                    "workflow": workflow,
                    "size_bytes": size,
                    "run_id": RUN_IDS.get(workflow, 0),
                    "artifact_id": 5000 + index,
                    "expires_at": EXPIRES,
                }
                for index, (name, workflow, size) in enumerate(sizes, 1)
            ],
        }
    )


def _base_run(workflow: str, run_id: int, conclusion: str = "success", status: str = "completed"):
    return {
        "workflow": workflow,
        "run_id": run_id,
        "run_number": run_id - 8000,
        "status": status,
        "conclusion": conclusion,
        "url": f"{RUNS}/{run_id}",
    }


def _timings(tool: str, files: int, findings: list[str], errors: list[str] = ()) -> str:  # type: ignore[assignment]
    rows = [{"file": f"src/File{index:03d}.cc", "status": "passed"} for index in range(files)]
    rows += [{"file": name, "status": "findings"} for name in findings]
    rows += [{"file": name, "status": "error"} for name in errors]
    return json.dumps({"tool": tool, "selected_files": len(rows), "files": rows})


def _diagnostics(
    tool: str,
    by_file: dict[str, list[list[object]]],
    changed: dict[str, list[list[object]]] | None = None,
) -> str:
    report: dict[str, object] = {"tool": tool, "shard": 1, "commit": MERGE, "diagnostics": by_file}
    if changed is not None:
        report["changed"] = changed
    return json.dumps(report)


# A header warning repeats across shards; error diagnostics and malformed rows are not warnings.
# The pull request changed Vehicle.h line 10 and MissionController.cc lines 7 and 9.
DIAGNOSTICS = {
    "analysis-artifacts/clang-tidy-clazy-output-1/clang-tidy-diagnostics.json": _diagnostics(
        "clang-tidy",
        {
            "src/Vehicle/Vehicle.h": [
                [10, 5, "warning", "modernize-use-nodiscard"],
                [12, 1, "warning", "readability-identifier-naming"],
            ],
            "src/Vehicle/Vehicle.cc": [[40, 3, "warning", "readability-implicit-bool-conversion"]],
        },
        {"src/Vehicle/Vehicle.h": [[10, 5, "warning", "modernize-use-nodiscard"]]},
    ),
    "analysis-artifacts/clang-tidy-clazy-output-2/clang-tidy-diagnostics.json": _diagnostics(
        "clang-tidy",
        {
            "src/Vehicle/Vehicle.h": [[10, 5, "warning", "modernize-use-nodiscard"]],
            "src/MissionManager/MissionController.cc": [
                [7, 1, "warning", "modernize-use-nodiscard"],
                [9, 2, "error", "clang-diagnostic-error"],
                ["malformed"],
            ],
        },
        {
            "src/Vehicle/Vehicle.h": [[10, 5, "warning", "modernize-use-nodiscard"]],
            "src/MissionManager/MissionController.cc": [
                [7, 1, "warning", "modernize-use-nodiscard"],
                [9, 2, "error", "clang-diagnostic-error"],
            ],
        },
    ),
    "analysis-artifacts/clang-tidy-clazy-output-1/clazy-diagnostics.json": _diagnostics(
        "clazy",
        {"src/Vehicle/Vehicle.cc": [[5, 1, "warning", "-Wclazy-non-pod-global-static"]]},
        {},
    ),
}


PR_SIZES = [
    ("QGroundControl-aarch64.AppImage", "Linux", 192_280_813),
    ("QGroundControl-x86_64.AppImage", "Linux", 203_088_195),
    ("QGroundControl-installer-AMD64.exe", "Windows", 102_760_448),
    ("QGroundControl.dmg", "MacOS", 351_272_960),
    ("QGroundControl-linux-arm64-v8a.apk", "Android", 89_128_960),
    ("QGroundControl.ipa", "iOS", 81_146_176),
]
BASE_SIZES = [
    ("QGroundControl-aarch64.AppImage", "Linux", 192_276_717),
    ("QGroundControl-x86_64.AppImage", "Linux", 203_088_195),
    ("QGroundControl-installer-AMD64.exe", "Windows", 102_700_000),
    ("QGroundControl.dmg", "MacOS", 351_400_000),
    ("QGroundControl-linux-arm64-v8a-armeabi-v7a.apk", "Android", 170_000_000),
    ("QGroundControl.ipa", "iOS", 81_183_320),
]
BASE_RUNS = [
    _base_run("Linux", 8801),
    _base_run("Windows", 8802),
    _base_run("MacOS", 8803, conclusion="failure"),
    _base_run("Android", 8804),
    _base_run("iOS", 8807),
]
MANIFEST = [
    ("test-results-linux-coverage-unit", "Linux"),
    ("test-results-linux-coverage-integration", "Linux"),
    ("test-results-linux-sanitizers-unit", "Linux"),
    ("test-results-linux-sanitizers-integration", "Linux"),
    ("test-results-macos-unit", "MacOS"),
    ("test-results-macos-integration", "MacOS"),
    ("test-results-portable-windows", "Windows"),
    ("coverage-report", "Linux"),
]
OTHERS = [
    _workflow("CI Scripts", "success", 9911, seconds=95),
    _workflow("CodeQL", "success", 9912, seconds=150),
    _workflow("Docker", "success", 9913, seconds=610),
]


def _manifest(entries: list[tuple[str, str]], **extra: object) -> str:
    return json.dumps(
        [{"name": name, "workflow": workflow, "run_id": 1, **extra} for name, workflow in entries]
    )


def _linux_jobs(run_id: int, *, failed: bool = False) -> tuple[dict[str, object], ...]:
    coverage = _job(
        "Test + Coverage linux_gcc_64 Debug",
        run_id,
        2,
        seconds=1420,
        conclusion="failure" if failed else "success",
        failed_steps=(("Run and report tests", 14),) if failed else (),
    )
    gate_failed = (("Require every leg to pass", 3),) if failed else ()
    return (
        _job("changes / Detect Changes", run_id, 1, seconds=12),
        _job("Release linux_gcc_64", run_id, 3, seconds=1210),
        coverage,
        _job("Sanitizers linux_gcc_64 Debug (ASan+UBSan)", run_id, 4, seconds=1305),
        _job(
            "Linux",
            run_id,
            5,
            seconds=4,
            conclusion="failure" if failed else "success",
            failed_steps=gate_failed,
        ),
    )


def write_scenario(base: Path, scenario: str) -> dict[str, str]:
    """Write a scenario's inputs below *base* and return the comment step's environment."""
    linux_unit = [*SLOW, *_passing("Unit", 374)]
    # The base ran one test this pull request removed and lacked the one it added.
    base_unit = [*SLOW[:-1], ("RetiredLinkTest", "passed", 1.0, "", ""), *_passing("Unit", 374)]
    files: dict[str, str] = {
        "artifacts/download-manifest.json": _manifest(MANIFEST, downloaded=True),
        "artifacts/test-results-linux-coverage-unit/junit-results-linux-coverage-unit.xml": junit_xml(
            linux_unit, 83
        ),
        "artifacts/test-results-linux-coverage-integration/junit.xml": junit_xml(
            _passing("Integration", 61, 4.0), 412
        ),
        "artifacts/test-results-linux-sanitizers-unit/junit.xml": junit_xml(linux_unit, 141),
        "artifacts/test-results-linux-sanitizers-integration/junit.xml": junit_xml(
            _passing("Integration", 61, 6.0), 380
        ),
        "artifacts/test-results-macos-unit/junit.xml": junit_xml(
            [*_passing("Unit", 378), ("SerialLinkTest", "skipped", 0, "", "")], 96
        ),
        "artifacts/test-results-macos-integration/junit.xml": junit_xml(
            _passing("Integration", 61, 3.0), 205
        ),
        "artifacts/test-results-portable-windows/junit.xml": junit_xml(_passing("Portable", 10), 4),
        "artifacts/coverage-report/coverage-summary.json": _coverage((66_120, 99_400)),
        "artifacts/pre-commit-results/pre-commit-results.json": json.dumps(
            {
                "exit_code": "0",
                "passed": "41",
                "failed": "0",
                "skipped": "17",
                "failed_hooks": [],
                "run_url": f"{RUNS}/9905",
            }
        ),
        "analysis-artifacts/clang-tidy-clazy-output-1/clang-tidy-timings.json": _timings(
            "clang-tidy", 75, []
        ),
        "analysis-artifacts/clang-tidy-clazy-output-1/clazy-timings.json": _timings(
            "clazy", 74, ["src/Vehicle/Vehicle.cc"]
        ),
        "analysis-artifacts/clang-tidy-clazy-output-2/clang-tidy-timings.json": _timings(
            "clang-tidy", 75, []
        ),
        "analysis-artifacts/clang-tidy-clazy-output-2/clazy-timings.json": _timings(
            "clazy", 75, []
        ),
        **DIAGNOSTICS,
        f"profile-artifacts/{mod.PROFILE_JSON}": _profile(
            10_800, {QML_HEADER: (5723.7, 663), "src/Vehicle/Vehicle.h": (412.0, 131)}
        ),
        f"base-profile-artifacts/{mod.PROFILE_JSON}": _profile(10_000, {QML_HEADER: (5600, 660)}),
        "pr-sizes.json": _sizes(HEAD, PR_SIZES, []),
        "base-sizes.json": _sizes(BASE, BASE_SIZES, BASE_RUNS),
        "base-artifacts/download-manifest.json": _manifest(
            [
                ("test-results-linux-coverage-unit", "Linux"),
                ("test-results-macos-unit", "MacOS"),
                ("coverage-report", "Linux"),
            ],
            downloaded=True,
        ),
        "base-artifacts/test-results-linux-coverage-unit/junit.xml": junit_xml(base_unit, 80),
        "base-artifacts/test-results-macos-unit/junit.xml": junit_xml(
            [*_passing("Unit", 378), ("SerialLinkTest", "skipped", 0, "", "")], 95
        ),
        "base-artifacts/coverage-report/coverage-summary.json": _coverage((66_050, 99_380)),
    }
    platforms = [
        _workflow("Linux", "success", 9901, seconds=1610, jobs=_linux_jobs(9901)),
        _workflow("Windows", "success", 9902, seconds=1202, attempt=2, elapsed=2404),
        _workflow("MacOS", "success", 9903, seconds=1688),
        _workflow("Android", "success", 9904, seconds=1324),
        _workflow("iOS", "success", 9907, seconds=2314),
    ]
    precommit = _workflow("pre-commit-required", "success", 9905, seconds=110)
    analysis = _workflow("Code Analysis", "success", 9906, seconds=372)
    others = list(OTHERS)
    env = {
        "BUILD_STATUS_JSON": "build-status.json",
        "REPO": "mavlink/qgroundcontrol",
        "PR_NUMBER": "15370",
        "COMMIT_SHA": HEAD,
        "BASE_SHA": BASE,
        "TRIGGERED_BY": "Android",
    }

    if scenario == "failures":
        failing_unit = [
            ("MissionControllerTest", "failed", 95.2, "Failed", QT_FAILURE),
            ("FTPManagerTest", "failed", 120.0, "Timeout", TIMEOUT_OUTPUT),
            *SLOW[1:3],
            *_passing("Unit", 373),
        ]
        files[
            "artifacts/test-results-linux-coverage-unit/junit-results-linux-coverage-unit.xml"
        ] = junit_xml(failing_unit, 131)
        files["artifacts/test-results-linux-sanitizers-unit/junit.xml"] = junit_xml(
            [
                ("VehicleLinkManagerTest", "failed", 7.5, "Failed", ASAN_FAILURE),
                *_passing("Unit", 378),
            ],
            150,
        )
        files["artifacts/pre-commit-results/pre-commit-results.json"] = json.dumps(
            {
                "exit_code": "1",
                "passed": "39",
                "failed": "2",
                "skipped": "17",
                "failed_hooks": ["clang-format", "ruff check"],
                "run_url": f"{RUNS}/9905",
            }
        )
        del files["artifacts/test-results-portable-windows/junit.xml"]
        files["artifacts/download-manifest.json"] = json.dumps(
            [
                *json.loads(files["artifacts/download-manifest.json"]),
                {"name": "test-results-portable-windows-arm64", "workflow": "Windows"}
                | {"run_id": 1, "downloaded": False},
            ]
        )
        files["pr-sizes.json"] = _sizes(
            HEAD,
            [
                ("QGroundControl-aarch64.AppImage", "Linux", 192_280_813),
                ("QGroundControl-x86_64.AppImage", "Linux", 207_502_131),
                ("QGroundControl.dmg", "MacOS", 351_272_960),
                ("QGroundControl-linux-arm64-v8a.apk", "Android", 89_128_960),
            ],
            [],
        )
        platforms[0] = _workflow(
            "Linux", "failure", 9901, seconds=1655, jobs=_linux_jobs(9901, failed=True)
        )
        platforms[1] = _workflow(
            "Windows",
            "failure",
            9902,
            seconds=941,
            jobs=(
                _job("changes / Detect Changes", 9902, 1, seconds=10),
                _job(
                    "Build x64 Release",
                    9902,
                    2,
                    conclusion="failure",
                    seconds=905,
                    failed_steps=(("Build", 9),),
                ),
                _job(
                    "Build arm64 Release",
                    9902,
                    4,
                    conclusion="failure",
                    seconds=155,
                    runner_lost={
                        "step": "Build Setup",
                        "started_at": "2026-02-17T11:02:56Z",
                        "completed_at": "2026-02-17T11:05:31Z",
                    },
                ),
                _job("Windows", 9902, 3, conclusion="failure", seconds=3),
            ),
        )
        precommit = _workflow(
            "pre-commit-required",
            "failure",
            9905,
            seconds=131,
            jobs=(
                _job(
                    "pre-commit",
                    9905,
                    1,
                    conclusion="failure",
                    seconds=125,
                    failed_steps=(("Run pre-commit", 9),),
                ),
            ),
        )
        others[0] = _workflow(
            "CI Scripts",
            "failure",
            9911,
            seconds=95,
            jobs=(
                _job(
                    "Test CI Scripts (py3.12)",
                    9911,
                    1,
                    conclusion="failure",
                    failed_steps=(("Run CI script tests", 8),),
                ),
            ),
        )
        env["TRIGGERED_BY"] = "Linux"
    elif scenario == "pending":
        for name in [
            *(path for path in files if "linux" in path or "windows" in path),
            "artifacts/coverage-report/coverage-summary.json",
        ]:
            files.pop(name, None)
        files = {
            name: text
            for name, text in files.items()
            if not name.startswith(("analysis-", "profile-"))
        }
        files["pr-sizes.json"] = _sizes(HEAD, [("QGroundControl.dmg", "MacOS", 351_272_960)], [])
        files["base-sizes.json"] = _sizes(
            BASE,
            [("QGroundControl.dmg", "MacOS", 351_400_000)],
            [*BASE_RUNS[:2], _base_run("MacOS", 8803, status="in_progress", conclusion="")],
        )
        platforms = [
            _workflow("Linux", "running", 9901),
            _workflow("Windows", "pending", None),
            platforms[2],
            _workflow(
                "Android",
                "skipped",
                9904,
                seconds=21,
                jobs=(
                    _job("changes / Detect Changes", 9904, 1, seconds=11),
                    _job("Android (${{ matrix.host }})", 9904, 2, conclusion="skipped", seconds=0),
                    _job("Android", 9904, 3, seconds=3),
                ),
            ),
            _workflow("iOS", "running", 9907),
        ]
        analysis = _workflow("Code Analysis", "running", 9906)
        others[2] = _workflow("Docker", "running", 9913)
        env["TRIGGERED_BY"] = "MacOS"
    elif scenario == "no-base":
        # The PR base's own builds have not run (or their artifacts expired).
        files = {name: text for name, text in files.items() if not name.startswith("base-")}
        files["base-sizes.json"] = _sizes(BASE, [], [])
    elif scenario == "truncated":
        many_failures = [
            (f"Flaky{index:02d}Test", "failed", 2.0, "Failed", QT_FAILURE) for index in range(25)
        ]
        files[
            "artifacts/test-results-linux-coverage-unit/junit-results-linux-coverage-unit.xml"
        ] = junit_xml([*many_failures, *_passing("Unit", 300)], 140)
        for index in range(30):
            files[f"artifacts/test-results-extra{index:02d}-unit/junit.xml"] = junit_xml(
                _passing("Extra", 3), 2
            )
        files["pr-sizes.json"] = _sizes(
            HEAD,
            [
                (f"QGroundControl-{index:02d}.zip", "Linux", (40 + index) * MIB)
                for index in range(40)
            ],
            [],
        )
        files["base-sizes.json"] = _sizes(
            BASE,
            [(f"QGroundControl-{index:02d}.zip", "Linux", 40 * MIB) for index in range(40)],
            BASE_RUNS,
        )
        platforms[0] = _workflow(
            "Linux", "failure", 9901, seconds=1655, jobs=_linux_jobs(9901, failed=True)
        )
    elif scenario != "all-passed":
        raise ValueError(scenario)

    status = {
        "repo": "mavlink/qgroundcontrol",
        "head_sha": HEAD,
        "platforms": platforms,
        "precommit": precommit,
        "analysis": analysis,
        "others": others,
    }
    files["build-status.json"] = json.dumps(status)
    write_files(base, files)
    return env


SCENARIOS = ["all-passed", "failures", "pending", "no-base", "truncated"]


@pytest.mark.parametrize("scenario", SCENARIOS)
def test_rendered_comment_matches_snapshot(
    tmp_path: Path, scenario: str, snapshot: SnapshotAssertion
) -> None:
    """Review layout changes in the .ambr diff; refresh with --snapshot-update."""
    env = write_scenario(tmp_path, scenario)
    comment = generate_comment(env, tmp_path, now_utc=NOW)
    assert len(comment) < mod.MAX_COMMENT_CHARS
    assert comment == snapshot


def _verdict(comment: str) -> str:
    return comment.splitlines()[2]


def _status(tmp_path: Path) -> dict[str, object]:
    return json.loads((tmp_path / "build-status.json").read_text())


def _write_status(tmp_path: Path, status: dict[str, object]) -> None:
    (tmp_path / "build-status.json").write_text(json.dumps(status))


@pytest.mark.parametrize("required", ["success", "failure"])
def test_advisory_failures_are_visible_without_failing_the_verdict(
    tmp_path: Path, required: str
) -> None:
    env = write_scenario(tmp_path, "all-passed")
    status = _status(tmp_path)
    advisory = _advisory_job_names()
    status["precommit"] = _workflow(
        "pre-commit-required",
        required,
        9905,
        jobs=(
            *(_job(name, 9905, i, conclusion="failure") for i, name in enumerate(advisory, 2)),
            _job("pre-commit", 9905, 1, conclusion=required),
        ),
    )
    _write_status(tmp_path, status)
    comment = generate_comment(env, tmp_path, NOW)
    failed = required == "failure"
    assert _verdict(comment).startswith(
        "❌ **1 workflow failed** (pre-commit-required)" if failed else "✅ **All builds passed**"
    )
    (others,) = (line for line in comment.splitlines() if line.startswith("**Other checks:**"))
    failures = comment.partition("### ❌ Failures")[2]
    assert ("pre-commit: " in failures) is failed
    for name in advisory:
        assert f"❌ [{name}](" in others
        assert name not in failures


def _advisory_job_names() -> list[str]:
    """The display names of the jobs that pre-commit.yml runs without letting them fail it."""
    job = load_workflow("pre-commit.yml")["jobs"]["advisory"]
    assert job["continue-on-error"] is True
    categories = job["strategy"]["matrix"]["category"]
    return [job["name"].replace("${{ matrix.category }}", name) for name in categories]


@pytest.mark.parametrize(
    ("states", "verdict"),
    [
        (["skipped", "skipped"], "⏭️ **No platform builds needed**"),
        (["success", "cancelled"], "🚫 **Builds cancelled**"),
        (["success", "action_required"], "⏳ **Builds in progress**"),
        (["success", "skipped"], "✅ **All builds passed**"),
    ],
)
def test_verdict_for_skipped_cancelled_and_unapproved_runs(
    tmp_path: Path, states: list[str], verdict: str
) -> None:
    status = {
        "platforms": [
            _workflow(f"P{index}", state, 9000 + index) for index, state in enumerate(states)
        ],
        "precommit": _workflow("pre-commit-required", "success", 9905),
    }
    write_files(tmp_path, {"build-status.json": json.dumps(status)})
    comment = generate_comment({"COMMIT_SHA": HEAD}, tmp_path, NOW)
    assert _verdict(comment).startswith(verdict)


def test_a_failed_other_check_fails_the_verdict(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    status = _status(tmp_path)
    status["others"] = [
        _workflow("Docker", "running", 9913),
        _workflow("CI Scripts", "failure", 9911),
        *OTHERS[1:2],
        _workflow("ClusterFuzzLite", "skipped", 9914),
    ]
    _write_status(tmp_path, status)

    comment = generate_comment(env, tmp_path, NOW)

    assert _verdict(comment).startswith("❌ **1 workflow failed** (CI Scripts)")
    assert "All builds passed" not in comment
    assert (
        f"**Other checks:** ❌ [CI Scripts]({RUNS}/9911) · 🔄 [Docker]({RUNS}/9913)"
        " · ✅ CodeQL · ⏭️ ClusterFuzzLite"
    ) in comment
    # Without its jobs, the failed run is still linked from the failures.
    assert f"- **CI Scripts**: failed · [run]({RUNS}/9911)" in comment


def test_code_analysis_is_a_gating_trigger(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    status = _status(tmp_path)
    status["analysis"] = _workflow("Code Analysis", "running", 9906)
    _write_status(tmp_path, status)
    assert _verdict(generate_comment(env, tmp_path, NOW)).startswith("⏳ **Builds in progress**")


def test_expired_base_artifacts_are_not_failed_downloads(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    manifest = tmp_path / "base-artifacts" / "download-manifest.json"
    entries = json.loads(manifest.read_text(encoding="utf-8"))
    entries.append(
        {"name": "test-results-windows-unit", "workflow": "Windows", "run_id": 802}
        | {"downloaded": False, "expired": True}
    )
    manifest.write_text(json.dumps(entries), encoding="utf-8")

    comment = generate_comment(env, tmp_path, NOW)
    assert "Could not download" not in comment
    assert (
        "⌛ Past artifact retention: `test-results-windows-unit` (Windows, base); "
        "comparisons with them are left out."
    ) in comment


def test_untrusted_names_cannot_inject_markup_or_mentions(tmp_path: Path) -> None:
    name = "Evil<img src=x>@octocat[x](https://bad.test)`Test"
    write_files(
        tmp_path,
        {
            "artifacts/test-results-evil/junit.xml": junit_xml(
                [(name, "failed", 1.0, "", "FAIL!  : ```\n   @octocat <script>")], 1
            ),
            "artifacts/pre-commit-results/pre-commit-results.json": json.dumps(
                {"failed": "1", "failed_hooks": ["@octocat"], "run_url": "javascript:alert(1)"}
            ),
            f"profile-artifacts/{mod.PROFILE_JSON}": _profile(1, {f"src/{name}|.h": (1.0, 1)}),
            "build-status.json": json.dumps(
                {
                    "platforms": [],
                    "precommit": _workflow("pre-commit-required", "failure", 9905),
                    "others": [{"name": "@octocat<b>", "state": "failure", "url": "javascript:1"}],
                }
            ),
        },
    )
    comment = generate_comment({}, tmp_path, NOW)
    # Outside code spans and blocks, markup is escaped and mentions are broken. Escaped
    # backticks are prose, so they must not pair with a code span's backtick.
    prose = re.sub(
        r"(`{2,})(?:(?!\1).)+\1|`[^`]+`",
        "",
        re.sub(r"(?s)````text.*?````", "", comment.replace("\\`", "")),
    )
    assert "<img" not in prose
    assert "<script>" not in prose
    assert "<b>" not in prose
    assert "@octocat" not in prose
    assert "Evil&lt;img src=x&gt;@\u200boctocat\\[x\\]\\(https://bad.test\\)\\`Test" in comment
    assert "](https://bad.test)" not in prose
    assert "javascript:" not in comment
    # Code keeps the text verbatim behind a fence longer than any backtick run in it.
    assert "````text\nFAIL!  : ```\n   @octocat <script>\n````" in comment
    assert "Failed: `@octocat`" in comment


def test_comment_shrinks_lists_to_fit_the_size_limit(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    env = write_scenario(tmp_path, "truncated")
    full = generate_comment(env, tmp_path, NOW)
    monkeypatch.setattr(mod, "MAX_COMMENT_CHARS", len(full) - 1)
    smaller = generate_comment(env, tmp_path, NOW)
    assert len(smaller) < len(full)
    assert "…and 20 more" in smaller  # 25 failed tests, 5 shown
    monkeypatch.setattr(mod, "MAX_COMMENT_CHARS", 2_000)
    clipped = generate_comment(env, tmp_path, NOW)
    assert len(clipped) <= 2_000
    assert clipped.endswith(
        "…comment truncated to fit GitHub's size limit; see the workflow runs.\n"
    )


def test_unreadable_junit_is_skipped(tmp_path: Path, caplog: pytest.LogCaptureFixture) -> None:
    write_files(tmp_path, {"artifacts/test-results-bad/junit.xml": "<testsuite"})
    comment = generate_comment({}, tmp_path, NOW)
    assert "Failed to parse JUnit results" in caplog.text
    assert "<details><summary>Tests:" not in comment


def test_tests_that_passed_on_retry_are_flagged_not_failed(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    integration = _passing("Integration", 60, 4.0)
    write_files(
        tmp_path,
        {
            "artifacts/test-results-linux-coverage-integration/junit.xml": merged_junit(
                [*integration, FLAKY], [passed(FLAKY)]
            )
        },
    )
    comment = generate_comment(env, tmp_path, NOW)
    assert _verdict(comment).startswith("✅ **All builds passed**")
    assert "| Linux | ✅ Passed | 26m 50s | 878 passed, ⚠️ 1 passed on retry |" in comment
    assert (
        "<details><summary>Tests: 1,327 passed, 0 failed, 1 skipped in 7 suites; "
        "1 passed on retry; 1 added, 1 removed vs base</summary>"
    ) in comment
    assert (
        "Passed on retry, after this first failure:\n\n"
        "- `MissionControllerTest` (linux-coverage-integration): `FAIL! : MissionControllerTest::"
        "_testGimbalRecalc() Compared values are not the same Actual (visualItems->count()): 3`"
    ) in comment


def test_a_test_that_fails_the_same_way_in_several_suites_is_listed_once(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    message = "FAIL!  : ATest::_a() 'valid' returned FALSE. ()\n"

    def failed(name: str, output: str) -> tuple[str, str, float, str, str]:
        return (name, "failed", 1.0, "Failed", output)

    suites = {
        "windows-integration": [failed("ATest", message)],
        "linux-coverage-integration": [
            failed("ATest", f"{message}   Loc: [/home/runner/ATest.cc(7)]\n"),
            failed("B$(id)", "FAIL!  : BTest::_b() b\n"),
        ],
        "macos-integration": [failed("ATest", "FAIL!  : ATest::_c() another failure\n")],
    }
    write_files(
        tmp_path,
        {
            f"artifacts/test-results-{suite}/junit.xml": junit_xml(cases, 1.0)
            for suite, cases in suites.items()
        },
    )
    comment = generate_comment(env, tmp_path, NOW)

    assert "**Failed tests** (2 tests; 4 of " in comment
    titles = re.findall(r"<summary>❌ (\S+) · (.*?)</summary>", comment)
    assert sorted(titles)[:2] == [
        ("ATest", "linux-coverage-integration, windows-integration"),
        ("ATest", "macos-integration"),
    ]
    assert len(titles) == 3
    # The fullest output stands for the group.
    assert comment.count("_a() 'valid' returned FALSE") == 1
    assert "Loc: [/home/runner/ATest.cc(7)]" in comment
    # A pull request names its tests, so the command leaves out what a shell would run.
    assert "Rerun locally: `ctest --test-dir build --output-on-failure -R '^(ATest)$'`" in comment


def test_functions_skipped_in_tests_that_ran_are_counted(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    output = "SKIP   : ATest::_a() No adapter\nTotals: 1 passed, 0 failed, 2 skipped, 0 blacklisted, 1ms\n"
    write_files(
        tmp_path,
        {
            "artifacts/test-results-linux-coverage-integration/junit.xml": junit_xml(
                [("ATest", "passed", 1.0, "", output)], 1.0
            )
        },
    )
    comment = generate_comment(env, tmp_path, NOW)
    assert "| `linux-coverage-integration` | Linux | 1 | 0 | 0 (2 functions) |" in comment


@pytest.mark.parametrize(
    ("base", "head", "listed"),
    [
        pytest.param([("A", 10.0)], [("A", 14.0)], "`A` 10s → 14s (linux)", id="both-exceeded"),
        pytest.param([("A", 100.0)], [("A", 110.0)], "", id="relative-too-small"),
        pytest.param([("A", 1.0)], [("A", 3.5)], "", id="absolute-too-small"),
        pytest.param(
            [("A.1", 5.0), ("A.2", 5.0)],
            [("A.1", 4.0), ("A.2", 3.0), ("A.3", 3.5)],
            "",
            id="resharded",
        ),
        pytest.param(
            [("A.1", 6.0), ("A.2", 6.0)],
            [("A", 20.0)],
            "`A` 12s → 20s (linux, shards 2 → 1)",
            id="resharded-and-slower",
        ),
        pytest.param([("A.1", 5.0), ("A.2", 5.0)], [("A.1", 30.0), ("A.2", -1.0)], "", id="failed"),
        pytest.param(
            [(f"T{i:02d}", 10.0) for i in range(12)],
            [(f"T{i:02d}", 20.0) for i in range(12)],
            "12 slower (many at once: a shared cause or a slower runner)",
            id="all-together",
        ),
    ],
)
def test_tests_slower_than_the_base_build(
    tmp_path: Path, base: list[tuple[str, float]], head: list[tuple[str, float]], listed: str
) -> None:
    for root, cases in (("base-artifacts", base), ("artifacts", head)):
        # A negative time stands for a failed test.
        rows = [
            (name, "passed" if seconds >= 0 else "failed", abs(seconds), "", "")
            for name, seconds in cases
        ]
        write_files(tmp_path, {f"{root}/test-results-linux/junit.xml": junit_xml(rows, 1)})
    comment = generate_comment({}, tmp_path, NOW)
    if listed:
        assert listed in comment
    else:
        assert "slower" not in comment.lower()


def test_base_line_names_each_platforms_base_run(tmp_path: Path) -> None:
    comment = generate_comment(write_scenario(tmp_path, "all-passed"), tmp_path, NOW)
    assert (
        "**Base:** [`aaaaaaa`](https://github.com/mavlink/qgroundcontrol/commit/" + BASE + ") · "
        f"Linux [#801]({RUNS}/8801) · Windows [#802]({RUNS}/8802) · "
        f"MacOS [#803]({RUNS}/8803) (failure) · Android [#804]({RUNS}/8804) · iOS [#807]({RUNS}/8807)"
    ) in comment
    pending = generate_comment(write_scenario(tmp_path / "p", "pending"), tmp_path / "p", NOW)
    assert (
        f"MacOS [#803]({RUNS}/8803) (still running) · Android: no build · iOS: no build" in pending
    )
    no_base = generate_comment(write_scenario(tmp_path / "n", "no-base"), tmp_path / "n", NOW)
    assert "has no builds of its own yet, so changes are not shown." in no_base
    (tmp_path / "n" / "base-sizes.json").unlink()
    unread = generate_comment(write_scenario(tmp_path / "n", "no-base"), tmp_path / "n", NOW)
    assert "its builds could not be read" not in unread
    (tmp_path / "n" / "base-sizes.json").unlink()
    unread = generate_comment({"BASE_SHA": BASE, "REPO": "o/r"}, tmp_path / "n", NOW)
    assert "**Base:** [`aaaaaaa`](https://github.com/o/r/commit/" in unread
    assert "its builds could not be read, so changes are not shown." in unread
    assert "**Base:**" not in generate_comment({}, tmp_path / "n", NOW)


@pytest.mark.parametrize(
    ("delta", "text"),
    [
        (0, "unchanged"),
        (4, "+4 B"),
        (-4_096, "-4.0 KB"),
        (19_865, "+19.4 KB"),
        (4_413_936, "+4.21 MB"),
        (-3 * MIB, "-3.00 MB"),
    ],
)
def test_size_changes_use_human_units(delta: int, text: str) -> None:
    assert mod._delta_size(delta) == text


def test_android_abi_variants_are_not_reported_as_size_reductions(tmp_path: Path) -> None:
    write_files(
        tmp_path,
        {
            "pr-sizes.json": _sizes(
                HEAD,
                [
                    ("QGroundControl-linux-arm64-v8a", "Android", 85 * MIB),
                    ("QGroundControl-mac-arm64-v8a", "Android", 85 * MIB),
                ],
                [],
            ),
            "base-sizes.json": _sizes(
                BASE,
                [
                    ("QGroundControl-linux-arm64-v8a-armeabi-v7a", "Android", 162 * MIB),
                    ("QGroundControl-mac-arm64-v8a", "Android", 87 * MIB),
                ],
                [_base_run("Android", 8804)],
            ),
        },
    )
    out = generate_comment({"BASE_SHA": BASE}, tmp_path, NOW)
    assert "| `QGroundControl-linux-arm64-v8a` | Android | 85.00 MB | — | — | 2026-02-24 |" in out
    assert (
        "| `QGroundControl-mac-arm64-v8a` | Android | 85.00 MB | -2.00 MB | -2.30% | 2026-02-24 |"
        in out
    )
    assert "Changes are against base `aaaaaaa`" in out


@pytest.mark.parametrize("base_sha", ["older-master", None])
def test_size_delta_rejects_another_commits_sizes(
    tmp_path: Path, base_sha: str | None, caplog: pytest.LogCaptureFixture
) -> None:
    baseline: dict[str, object] = {
        "artifacts": [{"name": "QGroundControl", "size_bytes": 78 * MIB}]
    }
    if base_sha is not None:
        baseline["head_sha"] = base_sha
    write_files(
        tmp_path,
        {
            "pr-sizes.json": json.dumps(
                {"artifacts": [{"name": "QGroundControl", "size_bytes": MIB}]}
            ),
            "base-sizes.json": json.dumps(baseline),
        },
    )
    out = generate_comment({"BASE_SHA": BASE}, tmp_path, NOW)
    assert "Ignoring base sizes" in caplog.text
    assert "| `QGroundControl` | — | 1.00 MB | — | — | — |" in out
    assert "No artifacts of base `aaaaaaa` to compare with." in out


def test_analysis_lists_likely_bugs_first_and_counts_every_changed_line_warning_by_check(
    tmp_path: Path,
) -> None:
    env = write_scenario(tmp_path, "all-passed")
    # 46 warnings of 14 checks; the most frequent check is first by path and is not bug-class.
    tidy = {
        "src/A.cc": [
            [line, 1, "warning", "performance-unnecessary-value-param"] for line in range(1, 31)
        ],
        "src/M.cc": [[n + 1, 1, "warning", f"performance-x{n:02d}"] for n in range(10)],
        "src/Z.cc": [
            [1, 1, "warning", "clang-analyzer-core.CallAndMessage"],
            *([line, 1, "warning", "bugprone-narrowing-conversions"] for line in (2, 3, 4)),
        ],
    }
    clazy = {"src/B.cc": [[line, 1, "warning", "-Wclazy-range-loop-detach"] for line in (1, 2)]}
    for report in tmp_path.glob("analysis-artifacts/**/*-diagnostics.json"):
        report.unlink()
    shard = "analysis-artifacts/clang-tidy-clazy-output-1"
    write_files(
        tmp_path,
        {
            f"{shard}/clang-tidy-diagnostics.json": _diagnostics("clang-tidy", tidy, tidy),
            f"{shard}/clazy-diagnostics.json": _diagnostics("clazy", clazy, clazy),
        },
    )
    collected = mod.collect_report(env, tmp_path, NOW)

    full, smaller, smallest = (mod.render_analysis(collected, limits) for limits in mod.LIMIT_STEPS)

    listed = re.findall(r"^- \[`(src/\S+)`\]\S* `(\S+)` ", full, re.M)
    assert listed[:5] == [
        ("src/Z.cc:1", "clang-analyzer-core.CallAndMessage"),
        ("src/Z.cc:2", "bugprone-narrowing-conversions"),
        ("src/Z.cc:3", "bugprone-narrowing-conversions"),
        ("src/Z.cc:4", "bugprone-narrowing-conversions"),
        ("src/A.cc:1", "performance-unnecessary-value-param"),
    ]
    assert len(listed) == 20
    assert "- …and 26 more\n\n" in full
    assert (
        "By check: `performance-unnecessary-value-param` 30, `bugprone-narrowing-conversions` 3,"
        " `-Wclazy-range-loop-detach` 2, `clang-analyzer-core.CallAndMessage` 1,"
        " `performance-x00` 1, `performance-x01` 1, `performance-x02` 1, `performance-x03` 1,"
        " `performance-x04` 1, `performance-x05` 1, …and 4 more checks\n\n"
    ) in full
    # The smaller limit sets shorten the list and the counts together.
    assert "- …and 36 more\n\n" in smaller
    assert (
        "`clang-analyzer-core.CallAndMessage` 1, `performance-x00` 1, …and 9 more checks" in smaller
    )
    assert "- …and 41 more\n\n" in smallest
    assert (
        "By check: `performance-unnecessary-value-param` 30, `bugprone-narrowing-conversions` 3,"
        " `-Wclazy-range-loop-detach` 2, …and 11 more checks\n\n"
    ) in smallest
    assert len(smallest) < len(smaller) < len(full)


def test_warnings_without_a_known_commit_are_not_linked(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    status = json.loads((tmp_path / "build-status.json").read_text())
    del status["head_sha"]
    (tmp_path / "build-status.json").write_text(json.dumps(status))
    for path in tmp_path.glob("analysis-artifacts/**/*-diagnostics.json"):
        report = json.loads(path.read_text())
        del report["commit"]
        path.write_text(json.dumps(report))
    comment = generate_comment({**env, "COMMIT_SHA": ""}, tmp_path, now_utc=NOW)
    assert "- `src/Vehicle/Vehicle.h:10` `modernize-use-nodiscard` (clang-tidy)" in comment
    assert "/blob/" not in comment


def test_analysis_without_changed_lines_says_so(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    for path in tmp_path.glob("analysis-artifacts/**/*-diagnostics.json"):
        report = json.loads(path.read_text())
        report["changed"] = {}
        path.write_text(json.dumps(report))
    comment = generate_comment(env, tmp_path, now_utc=NOW)
    assert "| no warnings on changed lines |" in comment
    assert "No warnings on lines this pull request changed." in comment


def test_qmllint_results_show_without_and_before_a_code_analysis_run(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    for path in tmp_path.glob("analysis-artifacts/**/*.json"):
        path.unlink()
    found = {"src/FlyView/FlyView.qml": [[12, 9, "warning", "missing-property"]]}
    write_files(
        tmp_path,
        {
            "analysis-artifacts/qmllint-output/qmllint-timings.json": _timings(
                "qmllint", 2, list(found)
            ),
            "analysis-artifacts/qmllint-output/qmllint-diagnostics.json": _diagnostics(
                "qmllint", found, found
            ),
        },
    )
    collected = mod.collect_report(env, tmp_path, NOW)
    limits = mod.LIMIT_STEPS[0]

    alone = mod.render_analysis(dataclasses.replace(collected, analysis_run=None), limits)
    assert "Code Analysis, 1 warning on changed lines" in alone
    assert "`missing-property` (qmllint)" in alone
    assert "Code Analysis run" not in alone

    pending = mod.render_analysis(
        dataclasses.replace(collected, analysis_run={"state": "running"}), limits
    )
    assert "`missing-property` (qmllint)" in pending
    assert "Still running" in pending


def test_analysis_from_older_artifacts_shows_only_totals(tmp_path: Path) -> None:
    env = write_scenario(tmp_path, "all-passed")
    for path in tmp_path.glob("analysis-artifacts/**/*-diagnostics.json"):
        report = json.loads(path.read_text())
        del report["changed"]
        path.write_text(json.dumps(report))
    comment = generate_comment(env, tmp_path, now_utc=NOW)
    assert "| 76 files analyzed |" in comment
    assert "| `clang-tidy` | 75 | 4 | 0 |" in comment
    assert "on changed lines" not in comment
    for path in tmp_path.glob("analysis-artifacts/**/*-diagnostics.json"):
        path.unlink()
    without = generate_comment(env, tmp_path, now_utc=NOW)
    assert "| `clazy` | 76 | 1 | 0 |" in without
    assert "Warnings are advisory." in without


@pytest.mark.parametrize(
    "profile",
    [
        "not json",
        "[]",
        "{}",
        '{"compile_time": {"frontend_ms": "x", "backend_ms": 1}, "hotspots": {}}',
        '{"compile_time": {"frontend_ms": 1, "backend_ms": 1}, "hotspots": []}',
        # A GCC build has no time traces.
        '{"compile_time": {"frontend_ms": 0, "backend_ms": 0}, "hotspots": {}}',
    ],
)
def test_unusable_build_profiles_leave_the_section_out(tmp_path: Path, profile: str) -> None:
    env = write_scenario(tmp_path, "all-passed")
    write_files(tmp_path, {f"profile-artifacts/{mod.PROFILE_JSON}": profile})
    assert "Build profile" not in generate_comment(env, tmp_path, NOW)


def test_malformed_and_empty_size_snapshots(tmp_path: Path) -> None:
    write_files(
        tmp_path,
        {
            "pr-sizes.json": json.dumps(
                {
                    "artifacts": [
                        {"name": "QGroundControl.dmg", "size_bytes": MIB},
                        {"name": "", "size_bytes": 10},
                        {"name": "bad", "size_bytes": "x"},
                        "bad-entry",
                    ]
                }
            )
        },
    )
    assert "| `QGroundControl.dmg` | — | 1.00 MB | — | — | — |" in generate_comment(
        {}, tmp_path, NOW
    )
    write_files(tmp_path, {"pr-sizes.json": json.dumps({"head_sha": "new", "artifacts": []})})
    assert "Artifacts:" not in generate_comment({}, tmp_path, NOW)


def test_missing_status_still_renders(tmp_path: Path) -> None:
    comment = generate_comment({"TRIGGERED_BY": "Linux"}, tmp_path, NOW)
    assert comment.startswith("## Build Results\n\n✅ **All builds passed**\n\n| Workflow |")
    assert "| pre-commit-required | ⚪ Not run | — | — | — | — |" in comment
    assert comment.endswith("<sub>Updated 2026-02-17 12:00 UTC · triggered by Linux</sub>\n")


def test_footer_defaults_to_the_triggering_run_and_collected_commit(tmp_path: Path) -> None:
    event = tmp_path / "event.json"
    event.write_text(json.dumps({"workflow_run": {"name": "iOS", "head_sha": "other"}}))
    status = {"repo": "owner/repo", "head_sha": HEAD, "platforms": []}
    write_files(tmp_path, {"build-status.json": json.dumps(status)})
    env = {"GITHUB_EVENT_PATH": str(event)}

    footer = generate_comment(env, tmp_path, NOW).rsplit("\n\n", 1)[-1]
    assert f"for [`0123456`](https://github.com/owner/repo/commit/{HEAD})" in footer
    assert "triggered by iOS" in footer
    assert "triggered by Linux" in generate_comment({**env, "TRIGGERED_BY": "Linux"}, tmp_path, NOW)
    assert "triggered by unknown" in generate_comment({}, tmp_path, NOW)


def test_main_writes_comment_and_job_summary(
    tmp_path: Path, gh_summary: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    for key, value in write_scenario(tmp_path, "all-passed").items():
        monkeypatch.setenv(key, value)
    output = tmp_path / "comment.md"
    assert mod.main(["--base-dir", str(tmp_path), "--output", str(output)]) == 0
    assert output.read_text(encoding="utf-8").startswith("## Build Results\n")
    assert gh_summary.read_text(encoding="utf-8") == output.read_text(encoding="utf-8")
