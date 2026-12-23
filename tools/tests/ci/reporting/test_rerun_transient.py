"""Tests for rerun_transient.py and the workflow that runs it."""

from __future__ import annotations

from typing import Any

import pytest
from ci.reporting import rerun_transient as mod

from ..._helpers import completed, evaluate_expression, load_workflow

REPO = "mavlink/qgroundcontrol"
FAILED_STEP = {
    "name": "Build",
    "status": "completed",
    "conclusion": "failure",
    "started_at": "2026-12-22T18:00:10Z",
    "completed_at": "2026-12-22T18:00:20Z",
}


def _log(*lines: str, second: int = 15) -> str:
    return "".join(f"2026-12-22T18:00:{second}.1234567Z {line}\n" for line in lines)


@pytest.mark.parametrize(
    ("lines", "cause"),
    [
        (["##[error]Error: Failed to get ID token: connect ETIMEDOUT 1.2.3.4:443"], "connection failed"),
        (["read: connection reset by peer", "##[error]grype had a non-zero exit status"], "connection failed"),
        (["##[error]failed to authorize: DeadlineExceeded: context deadline exceeded"], "connection failed"),
        (["##[error]Failed to CreateArtifact: Unable to make request: ENOTFOUND"], "DNS lookup failed"),
        (["##[error]nodename nor servname provided, or not known"], "DNS lookup failed"),
        (["##[error]\x1b[31mUnexpected HTTP response: 500"], "server error"),
        (["E: File has unexpected size. Mirror sync in progress?", "##[error]exit code 1"], "package mirror mid-sync"),
        (["QGC: Stapling failed after 6 attempts (exit 68)", "##[error]exit code 1"], "Apple's ticket service failed"),
        (
            ["##[error]iOS simulator boot test failed during boot (attempt 2/2): TimeoutExpired: x"],
            "simulator stalled",
        ),
        # Failures that a rerun only repeats.
        (["src/a.cc:1:1: error: expected ';'", "##[error]exit code 1"], ""),
        (["FAIL!  : LinkTest::_connect() Timed out waiting for link", "##[error]exit code 8"], ""),
        (["Error: HTTP status code: 403. A required agreement is missing", "##[error]exit code 1"], ""),
        (["##[error]SHA-256 mismatch for grype.tar.gz"], ""),
        (["##[error]iOS simulator boot test failed during launch (attempt 1/2): RuntimeError: x"], ""),
        # A recovered error far above the one that failed the step, and a log without any error.
        (["connect ETIMEDOUT", *["ok"] * mod.CONTEXT_LINES, "##[error]exit code 1"], ""),
        (["connect ETIMEDOUT"], ""),
    ],
)  # fmt: skip
def test_transient_cause_reads_the_end_of_the_failed_step(lines: list[str], cause: str) -> None:
    log = (
        _log("##[error]ETIMEDOUT", second=5) + _log(*lines) + _log("##[error]ETIMEDOUT", second=25)
    )
    assert mod.transient_cause(mod.step_log(log, FAILED_STEP)) == cause


class _GitHub:
    """The API as the script sees it: one finished run, its jobs, and the newest push run."""

    def __init__(self) -> None:
        self.run: dict[str, Any] = {
            "id": 7,
            "name": "Linux",
            "event": "push",
            "head_branch": "master",
            "run_attempt": 1,
            "workflow_id": 3,
            "html_url": "https://example.invalid/7",
        }
        self.newest = 7
        self.logs = {
            1: _log("##[error]connect ETIMEDOUT"),
            2: _log("##[error]Mirror sync in progress?"),
        }
        self.jobs = [
            {"id": 1, "name": "Debug", "conclusion": "failure", "steps": [FAILED_STEP]},
            {"id": 2, "name": "Release", "conclusion": "failure", "steps": [FAILED_STEP]},
            {"id": 3, "name": "Arm", "conclusion": "success", "steps": []},
            # The gate, whose log names no transient error.
            {"id": 4, "name": "Linux", "conclusion": "failure", "steps": [FAILED_STEP]},
        ]
        self.reruns: list[str] = []

    def gh(self, *args: str, **_: object):
        if "POST" in args:
            self.reruns.append(args[-1])
            return completed()
        if "--allow-escape-sequences" not in args:
            return completed("", 1, "pass --allow-escape-sequences to output it anyway")
        return completed(self.logs[int(args[-1].split("/")[-2])])

    def api(self, path: str) -> dict[str, Any]:
        assert path == (
            f"repos/{REPO}/actions/workflows/3/runs?branch=master&event=push&per_page=1"
        )
        return {"workflow_runs": [{"id": self.newest}]}


@pytest.fixture
def github(monkeypatch: pytest.MonkeyPatch) -> _GitHub:
    api = _GitHub()
    monkeypatch.setenv("GH_REPO", REPO)
    monkeypatch.setattr(mod, "triggering_run", lambda: api.run)
    monkeypatch.setattr(mod, "gh", api.gh)
    monkeypatch.setattr(mod, "gh_api_json", api.api)
    monkeypatch.setattr(mod, "list_run_jobs", lambda repo, run_id: api.jobs)
    return api


def test_reruns_when_every_failed_job_is_transient(github: _GitHub) -> None:
    # A lost runner leaves its step unfinished and no log.
    github.jobs[1]["steps"] = [{"name": "Build", "status": "in_progress", "conclusion": None}]
    del github.logs[2]
    assert mod.main([]) == 0
    assert github.reruns == [f"repos/{REPO}/actions/runs/7/rerun-failed-jobs"]


@pytest.mark.parametrize(
    "change",
    [
        lambda api: api.logs.update({2: _log("##[error]exit code 1")}),
        lambda api: api.jobs[1].update(steps=[]),
        lambda api: api.jobs.__delitem__(slice(0, 3)),
        lambda api: setattr(api, "newest", 8),
        lambda api: api.run.update(run_attempt=2),
        lambda api: api.run.update(head_branch="v5.1.0"),
        lambda api: api.run.update(event="pull_request"),
    ],
    ids=["real-failure", "no-failed-step", "gate-only", "newer-push", "second-attempt", "tag", "pull-request"],
)  # fmt: skip
def test_leaves_every_other_run_alone(github: _GitHub, change) -> None:
    change(github)
    assert mod.main([]) == 0
    assert not github.reruns


@pytest.mark.parametrize(
    ("change", "runs"),
    [
        ({}, True),
        ({"head_branch": "v5.1.0"}, False),
        ({"event": "pull_request"}, False),
        ({"conclusion": "cancelled"}, False),
        ({"run_attempt": 2}, False),
    ],
)
def test_workflow_starts_only_for_a_first_failed_master_push(change: dict, runs: bool) -> None:
    workflow = load_workflow("rerun-transient.yml")
    assert workflow["on"]["workflow_run"]["branches"] == ["master"]
    run = {"event": "push", "head_branch": "master", "conclusion": "failure", "run_attempt": 1}
    context = {"github": {"event": {"workflow_run": {**run, **change}}}}
    assert evaluate_expression(workflow["jobs"]["rerun"]["if"], context) is runs
