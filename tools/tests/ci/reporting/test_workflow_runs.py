"""Tests for cached GitHub workflow-run handling."""

from __future__ import annotations

import argparse
import json
from typing import TYPE_CHECKING

import pytest
from ci.reporting.workflow_runs import (
    WorkflowRunsFileError,
    add_workflow_run_query_args,
    configured_platform_workflows,
    load_workflow_runs,
    resolve_workflow_runs,
)

if TYPE_CHECKING:
    from pathlib import Path


def test_load_workflow_runs_validates_json_list(tmp_path: Path) -> None:
    path = tmp_path / "runs.json"
    runs = [{"id": 1, "name": "Linux"}, {"id": 2, "name": "Windows"}]
    path.write_text(json.dumps(runs), encoding="utf-8")
    assert load_workflow_runs(path) == runs

    for payload in ({"id": 1}, ["invalid"]):
        path.write_text(json.dumps(payload), encoding="utf-8")
        with pytest.raises(WorkflowRunsFileError):
            load_workflow_runs(path)


def test_load_workflow_runs_wraps_file_and_json_errors(tmp_path: Path) -> None:
    with pytest.raises(WorkflowRunsFileError, match="failed to read runs file"):
        load_workflow_runs(tmp_path / "missing.json")

    path = tmp_path / "runs.json"
    path.write_text("{invalid", encoding="utf-8")
    with pytest.raises(WorkflowRunsFileError, match="failed to read runs file"):
        load_workflow_runs(path)


def test_resolve_workflow_runs_uses_cache_or_fetcher(tmp_path: Path, capsys) -> None:
    path = tmp_path / "runs.json"
    path.write_text('[{"id": 2}]', encoding="utf-8")
    calls: list[tuple[str, str]] = []

    def fetcher(repo: str, sha: str) -> list[dict[str, int]]:
        calls.append((repo, sha))
        return [{"id": 3}]

    assert resolve_workflow_runs("owner/repo", "abc", str(path), fetcher) == [{"id": 2}]
    assert calls == []
    assert resolve_workflow_runs("owner/repo", "abc", "", fetcher) == [{"id": 3}]
    assert calls == [("owner/repo", "abc")]
    # The default snapshot path exists only once collect_build_status.py has run.
    assert resolve_workflow_runs("owner/repo", "abc", str(tmp_path / "none.json"), fetcher) == [
        {"id": 3}
    ]

    path.write_text("{invalid", encoding="utf-8")
    assert resolve_workflow_runs("owner/repo", "abc", str(path), fetcher) is None
    assert "failed to read runs file" in capsys.readouterr().err


def _query_parser(default_event: str = "") -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser()
    add_workflow_run_query_args(parser, default_event=default_event)
    return parser


@pytest.mark.parametrize(
    "config",
    [
        None,
        "{invalid",
        "[]",
        json.dumps({"build": {}}),
        json.dumps({"build": {"platform_workflows": " "}}),
    ],
)
def test_platform_workflows_fail_loudly_without_build_config(
    config: str | None,
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
) -> None:
    path = tmp_path / "build-config.json"
    if config is not None:
        path.write_text(config, encoding="utf-8")
    monkeypatch.setenv("CONFIG_FILE", str(path))

    with pytest.raises(ValueError, match=r"build\.platform_workflows"):
        configured_platform_workflows()
    argv = ["--repo", "o/r", "--head-sha", "abc"]
    with pytest.raises(SystemExit) as exc:
        _query_parser().parse_args(argv)
    assert exc.value.code == 2
    assert "argument --platform-workflows: " in capsys.readouterr().err
    # An explicit list needs no build config.
    assert _query_parser().parse_args(
        [*argv, "--platform-workflows", "Linux"]
    ).platform_workflows == ("Linux")


def test_cached_run_rejects_invalid_fields_before_selection(tmp_path: Path) -> None:
    path = tmp_path / "runs.json"
    path.write_text(json.dumps([{"name": "Linux", "status": ["completed"]}]), encoding="utf-8")
    with pytest.raises(WorkflowRunsFileError, match=r"status.*string"):
        load_workflow_runs(path)


def test_run_order_uses_instants_across_timezones() -> None:
    from ci.reporting.workflow_runs import group_runs_by_name

    runs = [
        {"name": "Linux", "id": 1, "created_at": "2026-01-01T02:00:00+03:00"},
        {"name": "Linux", "id": 2, "created_at": "2026-01-01T00:00:00Z"},
    ]
    assert [run["id"] for run in group_runs_by_name(runs, ["Linux"])["Linux"]] == [2, 1]
