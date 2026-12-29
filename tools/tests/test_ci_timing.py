"""Tests for tools/ci_timing.py."""

from __future__ import annotations

import ci_timing
import pytest

LOG = """\
build\tBuild\t2026-12-22T21:04:04Z | Compiler cache | ccache restored (fallback key) |
build\tBuild\t2026-12-22T21:04:04Z | GStreamer SDK | miss: built from scratch |
build\tBuild\t2026-12-22T21:04:04Z | CPM sources | restored (exact key) |
build\tBuild\t2026-12-22T21:04:04Z | Compiler cache | ccache: 1,124 of 1,189 (94.5%) hits (1,124 direct) |
build\tBuild\t2026-12-22T21:04:04Z | moc cache | 878 of 938 (93.6%) hits (this build) |
build\tBuild\t2026-12-22T21:04:04Z | QML cache | 283 of 608 (46.5%) hits (this build) |
"""


def _job(job_id: int, minutes: int, conclusion: str = "success") -> dict:
    end = f"2026-12-22T10:{minutes:02d}:30Z"
    step = {"started_at": "2026-12-22T10:00:30Z", "completed_at": end, "conclusion": "success"}
    return {
        "id": job_id,
        "name": "Build",
        "conclusion": conclusion,
        "created_at": "2026-12-22T10:00:00Z",
        "started_at": "2026-12-22T10:00:30Z",
        "completed_at": end,
        "steps": [{**step, "name": "Compile"}, {**step, "name": "Skip", "conclusion": "skipped"}],
    }


def test_cache_results_read_the_job_summary_rows() -> None:
    assert ci_timing.cache_results(LOG) == {
        "Compiler": 94.5,
        "moc": 93.6,
        "QML": 46.5,
        "CPM sources": 100.0,
        "GStreamer SDK": 0.0,
    }


@pytest.mark.parametrize("caches", [False, True])
def test_report_aggregates_finished_jobs(monkeypatch, capsys, caches) -> None:
    runs = [
        {"id": 1, "conclusion": "success"},
        {"id": 2, "conclusion": "cancelled"},
        {"id": 3, "conclusion": "failure"},
        {"id": 4, "conclusion": "success"},
    ]
    jobs = {1: [_job(11, 10), _job(12, 50, "cancelled")], 3: [_job(31, 20)]}
    logs = {11: LOG, 31: LOG.replace("miss:", "restored:").replace("93.6%", "73.6%")}
    paths = []

    def api(path):
        paths.append(path)
        return {"workflow_runs": runs}

    monkeypatch.setattr(ci_timing, "gh_api_json", api)
    monkeypatch.setattr(ci_timing, "list_run_jobs", lambda repo, run: jobs[run])
    monkeypatch.setattr(
        ci_timing,
        "fetch_cache_results",
        lambda repo, job: ci_timing.cache_results(logs[job["id"]]),
    )
    argv = ["-R", "o/r", "-w", "linux.yml", "--limit", "2", "--event", "push"]
    assert ci_timing.main([*argv, *(["--caches"] if caches else [])]) == 0
    assert paths == [
        "repos/o/r/actions/workflows/linux.yml/runs?status=completed&per_page=100&event=push"
    ]
    lines = capsys.readouterr().out.splitlines()
    row = "| linux.yml | Build | 2 | 15m 00s | 20m 00s | 30s |"
    assert lines[2] == (f"{row} 94.5% | 83.6% | 46.5% | 100% | 50% |" if caches else row)
    assert lines[-1] == "| linux.yml | Build | Compile | 15m 00s |"


def test_no_matching_runs_fail(monkeypatch, capsys) -> None:
    monkeypatch.setattr(ci_timing, "gh_api_json", lambda path: {"workflow_runs": []})
    assert ci_timing.main(["-w", "linux.yml"]) == 1
    assert "No finished runs match" in capsys.readouterr().out
