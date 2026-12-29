#!/usr/bin/env python3
"""Report CI job, queue and step times and cache hit rates over recent workflow runs.

Reads the GitHub API through an authenticated gh. Compare the output before and after a change
with --branch and --event: runs of pull requests and of master differ in jobs and caches.
"""

from __future__ import annotations

import argparse
import re
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from statistics import median
from typing import TYPE_CHECKING, Any
from urllib.parse import quote, urlencode

import _bootstrap as _bootstrap
from common.format import format_duration, format_percent
from common.gh_actions import (
    env_default,
    gh,
    gh_api_json,
    gh_warning,
    list_run_jobs,
    seconds_between,
)
from common.markdown import md_table

if TYPE_CHECKING:
    from collections.abc import Callable, Iterable

DEFAULT_WORKFLOWS = ("linux.yml", "windows.yml", "macos.yml", "android.yml", "ios.yml")
# Concurrent gh processes; GitHub throttles a client that opens many requests at once.
MAX_REQUESTS = 8
# Rows that build-setup and cmake_helper.py print to the log with the job summary.
_HIT_RATE = re.compile(r"\| (Compiler|moc|QML) cache \| .*?\(([\d.]+)%\) hits")
_RESTORED = re.compile(r"\| (CPM sources|GStreamer SDK) \| (restored|miss)\b")
CACHES = ("Compiler", "moc", "QML", "CPM sources", "GStreamer SDK")


def list_runs(repo: str, workflow: str, *, branch: str, event: str, limit: int) -> list[int]:
    """Return the ids of the workflow's newest completed runs, without cancelled or skipped ones."""
    query = {"status": "completed", "per_page": "100", "branch": branch, "event": event}
    query = urlencode({key: value for key, value in query.items() if value})
    data = gh_api_json(f"repos/{repo}/actions/workflows/{quote(workflow)}/runs?{query}")
    runs = [run for run in data["workflow_runs"] if run["conclusion"] in {"success", "failure"}]
    return [int(run["id"]) for run in runs[:limit]]


def finished_jobs(jobs: Iterable[dict[str, Any]]) -> list[dict[str, Any]]:
    """Return the jobs that ran to an end, whose times are comparable."""
    return [job for job in jobs if job.get("conclusion") in {"success", "failure"}]


def cache_results(log: str) -> dict[str, float]:
    """Return each cache's hit percentage in a job log; a restored archive counts as 100."""
    rates = {name: float(rate) for name, rate in _HIT_RATE.findall(log)}
    return rates | {name: 100.0 * (state == "restored") for name, state in _RESTORED.findall(log)}


def fetch_cache_results(repo: str, job: dict[str, Any]) -> dict[str, float]:
    result = gh("run", "view", "-R", repo, "--job", str(job["id"]), "--log", check=False)
    if result.returncode != 0:
        gh_warning(f"Cannot read the log of job {job['id']}: {result.stderr.strip()}")
        return {}
    return cache_results(result.stdout)


def _times(jobs: Iterable[dict[str, Any]], start: str, end: str) -> list[float]:
    values = (seconds_between(job.get(start), job.get(end)) for job in jobs)
    return [value for value in values if value is not None]


def _median(values: list[float], render: Callable[[float], str]) -> str:
    return render(median(values)) if values else "—"


def render_jobs(
    groups: dict[tuple[str, str], list[dict[str, Any]]], caches: dict[int, dict[str, float]]
) -> str:
    """One row per job, the slowest first."""
    rows = []
    for (workflow, name), jobs in groups.items():
        times = _times(jobs, "started_at", "completed_at")
        if not times:
            continue
        row = [
            workflow,
            name,
            len(jobs),
            format_duration(median(times)),
            format_duration(max(times)),
            _median(_times(jobs, "created_at", "started_at"), format_duration),
        ]
        if caches:
            results = [caches.get(job["id"], {}) for job in jobs]
            for cache in CACHES:
                rates = [result[cache] for result in results if cache in result]
                # An archive is restored or not, so its rate is a share of the jobs.
                share = sum(rates) / len(rates) if rates else 0.0
                archive = format_percent(share, digits=0) if rates else "—"
                row.append(archive if " " in cache else _median(rates, format_percent))
        rows.append((median(times), row))
    rows.sort(key=lambda item: -item[0])
    headers = ["Workflow", "Job", "Runs", "Median", "Longest", "Queued"]
    headers += CACHES if caches else ()
    return md_table(headers, [row for _, row in rows])


def render_steps(groups: dict[tuple[str, str], list[dict[str, Any]]], limit: int) -> str:
    """The *limit* slowest steps by median time."""
    rows = []
    for (workflow, name), jobs in groups.items():
        times: dict[str, list[float]] = defaultdict(list)
        for job in jobs:
            for step in job.get("steps") or []:
                if step.get("conclusion") != "skipped":
                    times[step["name"]] += _times([step], "started_at", "completed_at")
        rows += [(median(values), workflow, name, step) for step, values in times.items() if values]
    rows.sort(key=lambda row: -row[0])
    return md_table(
        ["Workflow", "Job", "Step", "Median"],
        [[workflow, name, step, format_duration(t)] for t, workflow, name, step in rows[:limit]],
    )


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Report CI job times and cache hit rates.")
    parser.add_argument(
        "-w",
        "--workflow",
        action="append",
        help=f"Workflow file (repeatable; default: {', '.join(DEFAULT_WORKFLOWS)})",
    )
    parser.add_argument(
        "-R", "--repo", default=env_default("GITHUB_REPOSITORY", "mavlink/qgroundcontrol")
    )
    parser.add_argument("--branch", default="", help="Only runs of this head branch")
    parser.add_argument("--event", default="", help="Only runs of this event, e.g. pull_request")
    parser.add_argument("--limit", type=int, default=10, help="Runs per workflow (default: 10)")
    parser.add_argument("--steps", type=int, default=15, help="Slowest steps to list (default: 15)")
    parser.add_argument(
        "--caches", action="store_true", help="Add cache hit rates (downloads every job's log)"
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    groups: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
    with ThreadPoolExecutor(MAX_REQUESTS) as pool:
        for workflow in args.workflow or DEFAULT_WORKFLOWS:
            runs = list_runs(
                args.repo, workflow, branch=args.branch, event=args.event, limit=args.limit
            )
            for jobs in pool.map(lambda run: list_run_jobs(args.repo, run), runs):
                for job in finished_jobs(jobs):
                    groups[workflow, job["name"]].append(job)
        jobs = [job for group in groups.values() for job in group] if args.caches else []
        results = pool.map(lambda job: fetch_cache_results(args.repo, job), jobs)
        caches = dict(zip([job["id"] for job in jobs], results, strict=True))
    if not groups:
        print("No finished runs match.")
        return 1
    print(render_jobs(groups, caches))
    if args.steps > 0:
        print(f"\n{render_steps(groups, args.steps)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
