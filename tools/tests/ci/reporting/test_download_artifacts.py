"""Tests for download_artifacts.py."""

from __future__ import annotations

import json
import subprocess
from pathlib import Path
from unittest.mock import patch

import pytest
from ci.reporting import download_artifacts as mod

from ..._helpers import completed


def test_artifact_prefixes_are_required() -> None:
    with pytest.raises(SystemExit):
        mod.parse_args(["--repo", "owner/repo", "--head-sha", "abc123"])
    with patch.object(mod, "list_workflow_runs_for_sha") as query:
        rc = mod.main(
            ["--repo", "owner/repo", "--head-sha", "abc123", "--artifact-prefixes", " , "]
        )
    assert rc == 1
    query.assert_not_called()


def test_latest_successful_runs_filter_by_name_status_and_conclusion() -> None:
    all_runs = [
        {"id": 1, "name": "Linux", "status": "completed", "conclusion": "success"},
        {"id": 2, "name": "Linux", "status": "in_progress", "conclusion": None},
        {"id": 3, "name": "Windows", "status": "completed", "conclusion": "failure"},
        {"id": 4, "name": "Other", "status": "completed", "conclusion": "success"},
    ]

    runs = mod.select_latest_successful_runs(all_runs, ["Linux", "Windows"])

    assert len(runs) == 1
    assert runs[0]["id"] == 1
    assert runs[0]["name"] == "Linux"


def test_download_run_artifacts_failure_returns_false() -> None:
    with patch.object(mod, "gh", return_value=completed(stderr="bad", returncode=1)):
        ok = mod.download_run_artifacts(123, "owner/repo", Path("artifacts"), ["coverage-report"])
    assert ok is False


def test_download_run_artifacts_timeout_returns_false() -> None:
    timeout = subprocess.TimeoutExpired(["gh", "run", "download"], mod.DOWNLOAD_TIMEOUT_SECONDS)
    with patch.object(mod, "gh", side_effect=timeout):
        assert mod.download_run_artifacts(123, "owner/repo", Path("artifacts"), ["a"]) is False


def test_download_run_artifacts_passes_selected_names() -> None:
    with patch.object(mod, "gh", return_value=completed()) as mock_gh:
        ok = mod.download_run_artifacts(
            123,
            "owner/repo",
            Path("artifacts"),
            ["coverage-report", "test-results-linux_gcc_64"],
        )
    assert ok is True
    args = mock_gh.call_args.args
    assert args[:3] == ("run", "download", "123")
    assert "-n" in args
    assert "coverage-report" in args
    assert "test-results-linux_gcc_64" in args


def test_download_run_artifacts_isolates_a_single_artifact() -> None:
    with patch.object(mod, "gh", return_value=completed()) as mock_gh:
        assert mod.download_run_artifacts(1, "o/r", Path("artifacts"), ["coverage-report"])
        assert mod.download_run_artifacts(1, "o/r", Path("artifacts"), ["a", "b"])
    single, several = (call.args for call in mock_gh.call_args_list)
    assert single[single.index("--dir") + 1] == str(Path("artifacts") / "coverage-report")
    assert several[several.index("--dir") + 1] == "artifacts"


def test_manifest_maps_downloads_to_workflows_and_keeps_earlier_entries(tmp_path: Path) -> None:
    runs = [{"id": 7, "name": "Linux", "status": "completed", "conclusion": "failure"}]
    artifacts = [{"name": "test-results-linux-unit"}, {"name": "coverage-report"}]
    (tmp_path / "pre-commit-results").mkdir()
    mod.write_manifest(tmp_path, [{"name": "older", "workflow": "MacOS", "run_id": 3}])

    def download(run_id: int, repo: str, output_dir: Path, names: list[str]) -> bool:
        for name in names:
            (output_dir / name).mkdir(parents=True)
            (output_dir / name / "file.txt").write_text("x")
        return True

    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=artifacts),
        patch.object(mod, "download_run_artifacts", side_effect=download),
    ):
        rc = mod.main(
            [
                "--repo",
                "o/r",
                "--head-sha",
                "abc",
                "--workflows",
                "Linux",
                "--output-dir",
                str(tmp_path),
                "--artifact-prefixes",
                "coverage-report,test-results-",
                "--include-failed",
            ]
        )
    assert rc == 0
    assert json.loads((tmp_path / mod.MANIFEST_NAME).read_text()) == [
        {"name": "coverage-report", "workflow": "Linux", "run_id": 7, "downloaded": True},
        {"name": "older", "workflow": "MacOS", "run_id": 3},
        {"name": "test-results-linux-unit", "workflow": "Linux", "run_id": 7, "downloaded": True},
    ]
    assert mod.MANIFEST_NAME not in {path.name for path in mod.list_downloaded_files(tmp_path)}


def test_expired_artifacts_are_recorded_instead_of_downloaded(tmp_path: Path) -> None:
    runs = [{"id": 42, "name": "Linux", "status": "completed", "conclusion": "success"}]
    expired = [{"name": "test-results-linux-unit", "size_in_bytes": 1, "expired": True}]
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=expired),
        patch.object(mod, "download_run_artifacts") as download,
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--output-dir",
                str(tmp_path),
                "--workflows",
                "Linux",
                "--artifact-prefixes",
                "test-results-",
                "--allow-missing",
            ],
        )
    assert rc == 0
    download.assert_not_called()
    assert json.loads((tmp_path / mod.MANIFEST_NAME).read_text(encoding="utf-8")) == [
        {
            "name": "test-results-linux-unit",
            "workflow": "Linux",
            "run_id": 42,
            "downloaded": False,
            "expired": True,
        }
    ]


def test_main_returns_two_when_no_artifacts_match_prefixes(tmp_path: Path) -> None:
    runs = [{"id": 42, "name": "Linux", "status": "completed", "conclusion": "success"}]
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(
            mod,
            "select_latest_successful_runs",
            return_value=runs,
        ),
        patch.object(
            mod,
            "list_run_artifacts",
            return_value=[{"name": "unrelated-artifact", "size_in_bytes": 1}],
        ),
        patch.object(
            mod,
            "download_run_artifacts",
            return_value=True,
        ),
        patch.object(
            mod,
            "list_downloaded_files",
            return_value=[],
        ),
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--output-dir",
                str(tmp_path),
                "--workflows",
                "Linux",
                "--artifact-prefixes",
                "coverage-report",
            ],
        )
    assert rc == 2


def test_main_returns_one_on_invalid_runs_file(tmp_path: Path) -> None:
    runs_file = tmp_path / "runs.json"
    runs_file.write_text("{not-json", encoding="utf-8")

    rc = mod.main(
        [
            "--repo",
            "owner/repo",
            "--head-sha",
            "abc123",
            "--artifact-prefixes",
            "coverage-report",
            "--runs-cache",
            str(runs_file),
        ],
    )
    assert rc == 1


@pytest.mark.parametrize("conclusion", ["success", "failure", "cancelled"])
def test_optional_diagnostics_record_sizes_without_downloads(
    tmp_path: Path, conclusion: str, capsys: pytest.CaptureFixture[str]
) -> None:
    runs = [{"id": 42, "name": "Linux", "status": "completed", "conclusion": conclusion}]
    artifacts = [{"name": "QGroundControl.AppImage", "size_in_bytes": 100}]
    sizes_path = tmp_path / "sizes.json"
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=artifacts) as listing,
        patch.object(mod, "download_run_artifacts") as download,
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--workflows",
                "Linux",
                "--artifact-prefixes",
                "coverage-report,test-results-",
                "--sizes-out",
                str(sizes_path),
                "--include-failed",
                "--allow-missing",
            ]
        )
    assert rc == 0
    download.assert_not_called()
    listing.assert_called_once_with("owner/repo", 42)
    # A failed run's uploaded artifacts are complete, so --include-failed records them too.
    assert json.loads(sizes_path.read_text()) == {
        "head_sha": "abc123",
        "runs": [
            {
                "workflow": "Linux",
                "run_id": 42,
                "run_number": None,
                "status": "completed",
                "conclusion": conclusion,
                "url": "",
            }
        ],
        "artifacts": [_size("QGroundControl.AppImage", 100, "0.00 MB", "Linux", run_id=42)],
    }
    assert "continuing with build status only" in capsys.readouterr().out


@pytest.mark.parametrize("allow_missing", [False, True])
@pytest.mark.parametrize("partial_download", [False, True])
def test_download_failure_is_not_optional(
    tmp_path: Path, allow_missing: bool, partial_download: bool
) -> None:
    runs = [{"id": 42, "name": "Linux", "status": "completed", "conclusion": "success"}]
    if partial_download:
        (tmp_path / "coverage.xml").write_text("<coverage/>")
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=[{"name": "coverage-report"}]),
        patch.object(mod, "download_run_artifacts", return_value=False),
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--workflows",
                "Linux",
                "--output-dir",
                str(tmp_path),
                "--artifact-prefixes",
                "coverage-report",
                *(["--allow-missing"] if allow_missing else []),
            ]
        )
    assert rc == 1
    # The report names what it could not download.
    assert json.loads((tmp_path / mod.MANIFEST_NAME).read_text()) == [
        {"name": "coverage-report", "workflow": "Linux", "run_id": 42, "downloaded": False}
    ]


def test_optional_diagnostics_reject_advertised_empty_download(tmp_path: Path) -> None:
    runs = [{"id": 42, "name": "Linux", "status": "completed", "conclusion": "success"}]
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=[{"name": "coverage-report"}]),
        patch.object(mod, "download_run_artifacts", return_value=True),
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--workflows",
                "Linux",
                "--output-dir",
                str(tmp_path),
                "--artifact-prefixes",
                "coverage-report",
                "--allow-missing",
            ]
        )
    assert rc == 2


def test_earlier_downloads_into_the_output_dir_do_not_count(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    earlier = tmp_path / "coverage-report" / "index.html"
    earlier.parent.mkdir()
    earlier.write_text("<html/>")
    runs = [{"id": 9, "name": "pre-commit", "status": "completed", "conclusion": "failure"}]
    argv = ["--repo", "o/r", "--head-sha", "abc", "--workflows", "pre-commit", "--include-failed"]
    argv += ["--output-dir", str(tmp_path), "--artifact-prefixes", "pre-commit-results"]

    def download(run_id: int, repo: str, output_dir: Path, names: list[str]) -> bool:
        (output_dir / names[0]).mkdir()
        (output_dir / names[0] / "pre-commit-results.json").write_text("{}")
        return True

    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=[{"name": "pre-commit-results"}]),
        patch.object(mod, "download_run_artifacts", return_value=True),
    ):
        assert mod.main(argv) == 2
    assert "index.html" not in capsys.readouterr().out

    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", return_value=[{"name": "pre-commit-results"}]),
        patch.object(mod, "download_run_artifacts", side_effect=download),
    ):
        assert mod.main(argv) == 0
    out = capsys.readouterr().out
    assert "Downloaded 1 artifact file(s):\n  - pre-commit-results.json" in out
    assert "index.html" not in out


def test_only_triggering_run_never_falls_back_to_an_older_run(tmp_path: Path) -> None:
    runs = [
        {"id": run_id, "name": "Code Analysis", "status": "completed", "conclusion": "failure"}
        for run_id in (101, 100)
    ]
    with (
        patch.object(mod, "triggering_run", return_value={"id": 101}),
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(
            mod,
            "list_run_artifacts",
            side_effect=lambda repo, run_id: (
                [{"name": "clang-tidy-clazy-output-1", "size_in_bytes": 1}] if run_id == 100 else []
            ),
        ),
        patch.object(mod, "download_run_artifacts") as download_mock,
    ):
        rc = mod.main(
            [
                "--repo",
                "owner/repo",
                "--head-sha",
                "abc123",
                "--output-dir",
                str(tmp_path),
                "--workflows",
                "Code Analysis",
                "--artifact-prefixes",
                "clang-tidy-clazy-output",
                "--include-failed",
                "--allow-missing",
                "--only-triggering-run",
            ],
        )

    assert rc == 0
    download_mock.assert_not_called()


def _run(
    name: str,
    *,
    run_id: int,
    created_at: str = "2026-02-24T00:00:00Z",
    conclusion: str = "success",
    event: str = "pull_request",
) -> dict[str, object]:
    return {
        "id": run_id,
        "name": name,
        "created_at": created_at,
        "status": "completed",
        "conclusion": conclusion,
        "event": event,
    }


def _size(
    name: str,
    size_bytes: int,
    size_human: str,
    workflow: str = "",
    *,
    run_id: int = 0,
    artifact_id: int = 0,
    expires_at: str = "",
) -> dict[str, object]:
    return {
        "name": name,
        "size_bytes": size_bytes,
        "size_human": size_human,
        "workflow": workflow,
        "run_id": run_id,
        "artifact_id": artifact_id,
        "expires_at": expires_at,
    }


def test_sizes_use_latest_successful_run_per_workflow_and_event() -> None:
    runs = [
        _run("Linux", run_id=1),
        _run("Linux", run_id=2, created_at="2026-02-24T01:00:00Z"),
        _run("Linux", run_id=3, created_at="2026-02-24T02:00:00Z", event="push"),
        _run("Windows", run_id=4, created_at="2026-02-24T01:30:00+01:00"),
        _run("Windows", run_id=5, created_at="2026-02-24T00:40:00Z", conclusion="failure"),
        _run("Windows", run_id=6, created_at="2026-02-24T00:45:00Z"),
        _run("Other", run_id=7),
    ]
    listed = {
        run_id: [{"name": f"QGroundControl-{run_id}", "size_in_bytes": run_id}]
        for run_id in range(1, 8)
    }
    sizes = mod.collect_artifact_sizes(
        "owner/repo", runs, ["Linux", "Windows"], event="pull_request", listed=listed
    )
    assert [size["name"] for size in sizes] == ["QGroundControl-2", "QGroundControl-6"]


@pytest.mark.parametrize(("include_failed", "expected"), [(False, 1), (True, 2)])
def test_sizes_come_from_the_latest_completed_run_with_include_failed(
    include_failed: bool, expected: int
) -> None:
    runs = [
        _run("Linux", run_id=1),
        _run("Linux", run_id=2, created_at="2026-02-24T01:00:00Z", conclusion="failure"),
    ]
    listed = {
        run_id: [
            {
                "id": 500 + run_id,
                "name": "QGroundControl-x86_64",
                "size_in_bytes": run_id,
                "expires_at": "2026-03-03T00:00:00Z",
            }
        ]
        for run_id in (1, 2)
    }
    sizes = mod.collect_artifact_sizes(
        "owner/repo", runs, ["Linux"], listed=listed, include_failed=include_failed
    )
    assert sizes == [
        _size(
            "QGroundControl-x86_64",
            expected,
            "0.00 MB",
            "Linux",
            run_id=expected,
            artifact_id=500 + expected,
            expires_at="2026-03-03T00:00:00Z",
        )
    ]


def test_latest_runs_are_described_in_any_state() -> None:
    runs = [
        _run("Linux", run_id=1),
        {**_run("Linux", run_id=2, created_at="2026-02-24T01:00:00Z"), "status": "in_progress"}
        | {"conclusion": None, "run_number": 12, "html_url": "https://example.test/2"},
        _run("MacOS", run_id=3, conclusion="failure", event="push"),
    ]
    assert mod.describe_latest_runs(runs, ["Linux", "MacOS"], event="pull_request") == [
        {
            "workflow": "Linux",
            "run_id": 2,
            "run_number": 12,
            "status": "in_progress",
            "conclusion": "",
            "url": "https://example.test/2",
        }
    ]


def test_sizes_keep_only_distributable_artifacts() -> None:
    listed = {
        11: [
            {"name": "QGroundControl-x86_64", "size_in_bytes": 1024 * 1024},
            {"name": "QGroundControl.apk", "size_in_bytes": 2048},
            {"name": "test-results-linux", "size_in_bytes": 100},
            {"name": "coverage-report", "size_in_bytes": 100},
            {"name": "emulator-diagnostics-linux-emulator-1", "size_in_bytes": 100},
            {"name": "random-tool-output", "size_in_bytes": 4096},
        ]
    }
    sizes = mod.collect_artifact_sizes(
        "owner/repo", [_run("Linux", run_id=11)], ["Linux"], listed=listed
    )
    assert sizes == [
        _size("QGroundControl-x86_64", 1024 * 1024, "1.00 MB", "Linux", run_id=11),
        _size("QGroundControl.apk", 2048, "0.00 MB", "Linux", run_id=11),
    ]


def test_sizes_list_unlisted_runs_and_tolerate_api_failures() -> None:
    def list_run_artifacts(repo: str, run_id: int) -> list[dict[str, object]]:
        assert repo == "owner/repo"
        if run_id == 51:
            raise RuntimeError("transient API error")
        return [{"name": "QGroundControl-installer-AMD64", "size_in_bytes": 2048}]

    runs = [_run("Linux", run_id=51), _run("Windows", run_id=52), _run("MacOS", run_id=53)]
    listed = {53: [{"name": "QGroundControl.dmg", "size_in_bytes": 4096}]}
    with patch.object(mod, "list_run_artifacts", side_effect=list_run_artifacts) as listing:
        sizes = mod.collect_artifact_sizes(
            "owner/repo", runs, ["Linux", "Windows", "MacOS"], listed=listed
        )
    assert sorted(call.args[1] for call in listing.call_args_list) == [51, 52]
    assert sizes == [
        _size("QGroundControl-installer-AMD64", 2048, "0.00 MB", "Windows", run_id=52),
        _size("QGroundControl.dmg", 4096, "0.00 MB", "MacOS", run_id=53),
    ]


def test_sizes_keep_the_largest_same_named_artifact() -> None:
    listed = {
        61: [{"name": "QGroundControl", "size_in_bytes": 337 * 1024 * 1024}],
        62: [{"name": "QGroundControl", "size_in_bytes": 247 * 1024 * 1024}],
    }
    runs = [_run("MacOS", run_id=61), _run("Android", run_id=62)]
    sizes = mod.collect_artifact_sizes("owner/repo", runs, ["Android", "MacOS"], listed=listed)
    assert sizes == [_size("QGroundControl", 337 * 1024 * 1024, "337.00 MB", "MacOS", run_id=61)]


def _sizes_main(tmp_path: Path, *options: str) -> int:
    return mod.main(
        [
            "--repo",
            "owner/repo",
            "--head-sha",
            "abc123",
            "--output-dir",
            str(tmp_path / "artifacts"),
            "--workflows",
            "Linux,Windows",
            "--artifact-prefixes",
            "coverage-report,test-results-",
            "--sizes-out",
            str(tmp_path / "sizes.json"),
            *options,
        ]
    )


def test_main_sorts_sizes_by_artifact_name(tmp_path: Path) -> None:
    runs = [_run("Linux", run_id=101), _run("Windows", run_id=102)]
    artifacts = {
        101: [{"name": "QGroundControl-x86_64", "size_in_bytes": 2 * 1024 * 1024}],
        102: [{"name": "QGroundControl-installer-AMD64", "size_in_bytes": 2 * 1024 * 1024}],
    }
    with (
        patch.object(mod, "list_workflow_runs_for_sha", return_value=runs),
        patch.object(mod, "list_run_artifacts", side_effect=lambda repo, run_id: artifacts[run_id]),
    ):
        assert _sizes_main(tmp_path, "--allow-missing") == 0
    assert json.loads((tmp_path / "sizes.json").read_text())["artifacts"] == [
        _size("QGroundControl-installer-AMD64", 2 * 1024 * 1024, "2.00 MB", "Windows", run_id=102),
        _size("QGroundControl-x86_64", 2 * 1024 * 1024, "2.00 MB", "Linux", run_id=101),
    ]


def test_main_never_keeps_stale_sizes(tmp_path: Path) -> None:
    sizes_path = tmp_path / "sizes.json"
    sizes_path.write_text(json.dumps({"head_sha": "old", "artifacts": [_size("QGC", 1, "")]}))
    with patch.object(mod, "list_workflow_runs_for_sha", return_value=[]):
        assert _sizes_main(tmp_path) == 0
    assert json.loads(sizes_path.read_text()) == {"head_sha": "abc123", "runs": [], "artifacts": []}
