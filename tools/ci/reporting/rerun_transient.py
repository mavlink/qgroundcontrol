#!/usr/bin/env python3
"""Rerun a master push build's failed jobs once when all of them failed for a transient reason.

A job counts as transient when its runner was lost, or when the end of its failed step's log shows
an error in TRANSIENT_ERRORS: a download, a service or a simulator that failed, not QGC's code. The
workflow_run event names the run. It is left alone after its first attempt, or once its workflow
has a newer push run: the runs share a concurrency group, so a rerun would cancel one that waits.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import (
    gh,
    gh_api_json,
    gh_error,
    gh_notice,
    list_run_jobs,
    require_repository,
    write_step_summary,
)
from common.markdown import md_table

from ci.reporting.collect_build_status import runner_lost
from ci.reporting.workflow_runs import triggering_run

FAILED_CONCLUSIONS = {"failure", "timed_out"}
# How far above a step's last error line its cause is looked for.
CONTEXT_LINES = 40
# Specific enough that a compile error, a failed test or a wrong checksum matches none of them.
TRANSIENT_ERRORS = {
    "DNS lookup failed": r"nodename nor servname|EAI_AGAIN|getaddrinfo ENOTFOUND"
    r"|Temporary failure in name resolution|Could not resolve host",
    "connection failed": r"\bETIMEDOUT\b|\bECONNRESET\b|connection reset by peer"
    r"|TLS handshake timeout|\bi/o timeout\b|net/http: request canceled"
    r"|(?:authorize|registry|https?://\S+).*context deadline exceeded",
    "request timed out": r"The operation was aborted due to timeout",
    "server error": r"[Uu]nexpected HTTP (?:response|status): 5\d\d"
    r"|requested URL returned error: 5\d\d|HTTP Error 5\d\d",
    "package mirror mid-sync": r"Mirror sync in progress\?",
    "Apple's ticket service failed": r"Stapling failed after \d+ attempts",
    "disk image not mounted": r"interstitial disk image was not found",
    "simulator stalled": r"iOS simulator boot test failed during \w+ .*TimeoutExpired",
}
_ANSI = re.compile(r"\x1b\[[0-9;]*m")


def step_log(log: str, step: dict[str, Any]) -> list[str]:
    """Return the log lines written while *step* ran, without timestamps and colors."""
    start, end = (str(step.get(key) or "")[:19] for key in ("started_at", "completed_at"))
    lines = []
    for line in log.splitlines():
        stamp, _, text = line.lstrip("\ufeff").partition(" ")
        if start <= stamp[:19] <= end:
            lines.append(_ANSI.sub("", text))
    return lines


def transient_cause(lines: list[str]) -> str:
    """Name the transient error behind the last error of a failed step's log, or return ''."""
    errors = [index for index, line in enumerate(lines) if "##[error]" in line]
    if not errors:
        return ""
    context = "\n".join(lines[max(0, errors[-1] - CONTEXT_LINES) : errors[-1] + 1])
    return next(
        (cause for cause, pattern in TRANSIENT_ERRORS.items() if re.search(pattern, context)), ""
    )


def job_log(repo: str, job_id: int) -> str:
    """Return a finished job's log, or '' when GitHub has none."""
    path = f"repos/{repo}/actions/jobs/{job_id}/logs"
    result = gh("api", path, retry_transient=True, check=False)
    # Newer gh releases print a log with color codes only when told to; older ones lack the option.
    if result.returncode and "--allow-escape-sequences" in result.stderr:
        result = gh("api", "--allow-escape-sequences", path, retry_transient=True, check=False)
    return result.stdout if result.returncode == 0 else ""


def diagnose(repo: str, job: dict[str, Any]) -> str:
    """Name the transient cause of a failed job, or return ''."""
    if runner_lost(repo, job):
        return "runner lost"
    failed = [step for step in job.get("steps") or [] if step.get("conclusion") == "failure"]
    # Later steps can fail only because the first one did.
    return transient_cause(step_log(job_log(repo, int(job["id"])), failed[0])) if failed else ""


def newest_push_run(repo: str, run: dict[str, Any]) -> int:
    """Return the id of the newest push run of *run*'s workflow on its branch."""
    path = f"repos/{repo}/actions/workflows/{int(run['workflow_id'])}/runs"
    data = gh_api_json(f"{path}?branch={run['head_branch']}&event=push&per_page=1")
    return int(data["workflow_runs"][0]["id"])


def main(argv: list[str] | None = None) -> int:
    argparse.ArgumentParser(description=__doc__).parse_args(argv)
    repo = require_repository()
    run = triggering_run()
    if not run:
        gh_error("GITHUB_EVENT_PATH holds no workflow_run event")
        return 1
    if run["event"] != "push" or run["head_branch"] != "master" or run["run_attempt"] != 1:
        print("Only the first attempt of a master push run is rerun")
        return 0

    # The gate job has the workflow's name and only repeats the other jobs' failures.
    jobs = [
        job
        for job in list_run_jobs(repo, run["id"])
        if job.get("conclusion") in FAILED_CONCLUSIONS and job["name"] != run["name"]
    ]
    causes = {job["name"]: diagnose(repo, job) for job in jobs}
    if not causes or not all(causes.values()):
        verdict = "Not rerun: a job failed for a reason that is not known to be transient."
    elif newest_push_run(repo, run) != run["id"]:
        verdict = "Not rerun: a newer push has its own run."
    else:
        gh("api", "--method", "POST", f"repos/{repo}/actions/runs/{run['id']}/rerun-failed-jobs")
        verdict = "Reran the failed jobs."
        gh_notice(f"{run['name']}: {', '.join(sorted(set(causes.values())))}", title=verdict)
    print(verdict)
    rows = [(name, cause or "unknown") for name, cause in causes.items()]
    write_step_summary(
        f"## [{run['name']}]({run['html_url']})\n\n{verdict}\n\n"
        f"{md_table(('Failed job', 'Transient cause'), rows)}\n"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
