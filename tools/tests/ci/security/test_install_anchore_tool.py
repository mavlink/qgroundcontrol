"""Grype and Syft bootstrap: integrity, retry, tool-cache layout and workflow contracts."""

from __future__ import annotations

import io
import json
import re
import shutil
import subprocess
import tarfile
import zipfile
from email.message import Message
from types import SimpleNamespace
from urllib.error import HTTPError

import pytest
from ci.security import install_anchore_tool as installer
from common.build_config import pinned_release
from common.io import sha256_file
from common.net import DownloadTimeLimitError

from ..._helpers import evaluate_expression, get_step, read_github_file
from .._workflows import local_action, step_groups, uses_action

SYFT = pinned_release("syft")


@pytest.fixture
def runner(monkeypatch):
    def select(system, arch):
        monkeypatch.setattr(installer, "host_arch", lambda: arch)
        monkeypatch.setattr(installer, "is_macos", lambda: system == "darwin")
        monkeypatch.setattr(installer, "is_windows", lambda: system == "windows")

    select("linux", "x86_64")
    return select


@pytest.fixture
def release(tmp_path):
    def build(member="syft", kind="tar.gz"):
        archive = tmp_path / f"release.{kind}"
        content = b"#!/bin/sh\necho Version\n"
        if kind == "zip":
            with zipfile.ZipFile(archive, "w") as file:
                file.writestr(member, content)
        else:
            with tarfile.open(archive, "w:gz") as tar:
                info = tarfile.TarInfo(member)
                info.size = len(content)
                tar.addfile(info, io.BytesIO(content))
        return archive

    return build


def _pin(archive, pin=SYFT):
    return pin._replace(sha256=dict.fromkeys(pin.sha256, sha256_file(archive)))


@pytest.mark.parametrize(
    ("tool", "system", "arch", "asset", "directory"),
    [
        ("grype", "linux", "x86_64", "linux_amd64.tar.gz", "grype/{version}/x64"),
        ("syft", "linux", "aarch64", "linux_arm64.tar.gz", "syft/{version}/arm64"),
        ("syft", "darwin", "aarch64", "darwin_arm64.tar.gz", "syft/{version}/arm64"),
        ("syft", "windows", "x86_64", "windows_amd64.zip", "syft.exe/{version}/x64"),
        ("syft", "windows", "aarch64", "windows_arm64.zip", "syft.exe/{version}/arm64"),
    ],
)
def test_retried_download_lands_where_the_action_looks(
    tmp_path, monkeypatch, runner, release, tool, system, arch, asset, directory
):
    runner(system, arch)
    pin = pinned_release(tool)
    name = f"{tool}.exe" if system == "windows" else tool
    archive = release(name, "zip" if system == "windows" else "tar.gz")
    calls = []

    def urlopen(request, **kwargs):
        calls.append(request.full_url)
        if len(calls) < 3:
            raise HTTPError(request.full_url, 504, "Gateway Timeout", Message(), None)
        return archive.open("rb")

    monkeypatch.setattr("common.net.urllib.request.urlopen", urlopen)
    monkeypatch.setattr("common.net.time", SimpleNamespace(sleep=lambda _: None))
    monkeypatch.setattr(installer.subprocess, "run", lambda command, **kwargs: None)
    binary = installer.install(tool, _pin(archive, pin), tmp_path / "cache")
    url = (
        f"https://github.com/anchore/{tool}/releases/download/v{pin.version}/"
        f"{tool}_{pin.version}_{asset}"
    )
    assert calls == [url] * 3
    installed = tmp_path / "cache" / directory.format(version=pin.version)
    assert binary == installed / name
    assert binary.stat().st_mode & 0o111
    assert installed.with_name(f"{installed.name}.complete").is_file()
    assert installer.install(tool, _pin(archive, pin), tmp_path / "cache") == binary
    assert len(calls) == 3


@pytest.mark.parametrize("failure", ["checksum", "execution", "missing-binary", "unpinned"])
def test_failed_install_never_publishes_cache_marker(
    tmp_path, monkeypatch, runner, release, failure
):
    archive = release("other" if failure == "missing-binary" else "syft")
    pin = _pin(archive)
    if failure == "checksum":
        pin = pin._replace(sha256=dict.fromkeys(pin.sha256, "0" * 64))
    elif failure == "unpinned":
        pin = pin._replace(sha256={})
    monkeypatch.setattr(
        "common.net.urllib.request.urlopen", lambda request, **kwargs: archive.open("rb")
    )
    if failure == "execution":

        def fail(command, **kwargs):
            raise subprocess.CalledProcessError(1, command)

        monkeypatch.setattr(installer.subprocess, "run", fail)
    with pytest.raises((RuntimeError, subprocess.CalledProcessError)):
        installer.install("syft", pin, tmp_path / "cache")
    assert not list((tmp_path / "cache").rglob("*.complete"))


def test_incomplete_cache_is_repaired_and_cli_exports_exact_version(
    tmp_path, monkeypatch, runner, release, gh_output
):
    cache = tmp_path / "cache"
    binary = cache / "syft" / SYFT.version / "x64/syft"
    binary.parent.mkdir(parents=True)
    binary.write_text("incomplete")
    digests = []

    def download(url, destination, *, expected_sha256, **kwargs):
        digests.append(expected_sha256)
        shutil.copyfile(release(), destination)

    monkeypatch.setattr("common.net.download_file", download)
    monkeypatch.setenv("RUNNER_TOOL_CACHE", str(cache))
    assert installer.main(["syft"]) == 0
    assert "Version" in binary.read_text()
    assert read_github_file(gh_output) == {"version": SYFT.version, "cmd": str(binary)}
    assert digests == [SYFT.sha256["linux-x86_64"]]


@pytest.fixture
def grype(tmp_path, monkeypatch):
    """Run the CLI with a fake Grype and database server; `failing` holds what does not work."""
    state = SimpleNamespace(
        failing=set(), commands=[], archive=tmp_path / "saved" / "db.tar.zst", loaded=False
    )
    digest = "ab" * 32

    def fetch_bytes(url, **kwargs):
        assert url == f"{installer.DATABASE_URL}/latest.json"
        if "listing" in state.failing:
            raise RuntimeError("no listing")
        return json.dumps({"path": "db_1.tar.zst", "checksum": f"sha256:{digest}"}).encode()

    def download_file(url, dest, *, expected_sha256, time_limit):
        assert (url, expected_sha256) == (f"{installer.DATABASE_URL}/db_1.tar.zst", digest)
        if "download" in state.failing:
            raise DownloadTimeLimitError("too slow")
        dest.write_text("current")

    def run(command, *, check=False, **kwargs):
        action = " ".join(command[1:3])
        state.commands.append(action)
        if action == "db import":
            state.loaded = "import" not in state.failing
            result = 0 if state.loaded else 1
        else:
            result = 0 if state.loaded and "age" not in state.failing else 1
        if check and result:
            raise subprocess.CalledProcessError(result, command)
        return subprocess.CompletedProcess(command, result)

    monkeypatch.setattr(installer, "install", lambda tool, pin, cache: cache / tool)
    monkeypatch.setattr(installer, "fetch_bytes", fetch_bytes)
    monkeypatch.setattr(installer, "download_file", download_file)
    monkeypatch.setattr(installer.subprocess, "run", run)
    state.digest = digest
    state.main = lambda: installer.main(
        ["grype", "--tool-cache", str(tmp_path), "--database", str(state.archive)]
    )
    return state


@pytest.mark.parametrize(
    ("failing", "saved", "database", "current"),
    [
        (set(), False, "true", True),
        (set(), True, "true", True),
        ({"listing"}, True, "true", False),
        ({"download"}, True, "true", False),
        ({"listing"}, False, "false", False),
        ({"download"}, False, "false", False),
        # A saved copy older than Grype accepts, or a damaged one.
        ({"download", "age"}, True, "false", False),
        ({"import"}, True, "false", False),
    ],
)
def test_grype_falls_back_to_the_saved_database_and_never_fails_the_job(
    grype, gh_output, capsys, failing, saved, database, current
):
    grype.failing = failing
    if saved:
        grype.archive.parent.mkdir()
        grype.archive.write_text("saved")

    assert grype.main() == 0
    outputs = read_github_file(gh_output)
    assert outputs["database"] == database
    assert ("::warning::Not scanned" in capsys.readouterr().out) == (database == "false")
    # Only a current database is saved for later builds.
    assert outputs.get("digest") == (grype.digest if current else None)
    if saved and "download" in failing:
        assert grype.archive.read_text() == "saved"


def test_a_second_scan_in_the_job_reuses_the_loaded_database(grype, gh_output):
    grype.loaded = True
    assert grype.main() == 0
    assert grype.commands == ["db status"]
    assert read_github_file(gh_output)["database"] == "true"
    assert "digest" not in read_github_file(gh_output)


def test_only_the_current_database_is_saved_and_the_scan_does_not_update_it():
    ((scan, steps),) = _steps_using("anchore/scan-action")
    assert scan["env"] == {"GRYPE_DB_AUTO_UPDATE": "false"}
    (restore,) = (step for step in steps if uses_action(step, "actions/cache/restore"))
    (save,) = (step for step in steps if uses_action(step, "actions/cache/save"))
    assert steps.index(restore) < steps.index(scan) < steps.index(save)
    assert restore["with"]["path"] == save["with"]["path"]
    assert save["with"]["key"].startswith(restore["with"]["restore-keys"])
    assert "steps.install-grype.outputs.digest != ''" in save["if"]
    # A cache outage must not fail a build either.
    assert restore["continue-on-error"] is save["continue-on-error"] is True
    # The Dev Container workflow has no other step that sets QGC_ACTIONS_CACHE_BACKEND.
    probe = next(step for step in steps if "cache_backend.py" in str(step.get("with")))
    assert steps.index(probe) < steps.index(restore)


def _steps_using(action):
    """Every step that uses *action*, with the steps of its job or composite action."""
    for _, _, steps in step_groups():
        for step in steps:
            if uses_action(step, action):
                yield step, steps


@pytest.mark.parametrize(
    ("tool", "action", "version"),
    [
        ("syft", "anchore/sbom-action", "v${{ steps.install-syft.outputs.version }}"),
        ("grype", "anchore/scan-action", "${{ steps.install-grype.outputs.version }}"),
    ],
)
def test_every_scan_reuses_the_verified_tool(tool, action, version):
    scans = list(_steps_using(action))
    assert scans
    for scan, steps in scans:
        install = get_step(steps, f"install-{tool}")
        assert re.search(rf"install_anchore_tool\.py\"? {tool}( --database |$)", install["run"])
        assert not install.get("continue-on-error", False)
        # A scan without its database would download it again, with no retry.
        database = "steps.install-grype.outputs.database == 'true'" if tool == "grype" else None
        assert scan.get("if") == (database or install.get("if"))
        assert steps.index(install) < steps.index(scan)
        assert scan["with"][f"{tool}-version"] == version


def test_pull_requests_scan_only_to_try_a_change_to_the_scan():
    scans = [
        step
        for _, _, steps in step_groups()
        for step in steps
        if local_action(step) == "scan-image"
    ]
    assert scans
    # test_devcontainer_workflow.py runs the step that decides the second one.
    assert {step["if"] for step in scans} == {
        "github.event_name != 'pull_request'",
        "steps.scan.outputs.scan == 'true'",
    }
    assert all(len({"image", "sbom"} & step["with"].keys()) == 1 for step in scans)
    categories = [step["with"]["category"] for step in scans]
    assert len(set(categories)) == len(categories)


def test_a_pull_request_scan_publishes_nothing_and_must_run():
    ((scan, steps),) = _steps_using("anchore/scan-action")
    (save,) = (step for step in steps if uses_action(step, "actions/cache/save"))
    (upload,) = (step for step in steps if uses_action(step, "github/codeql-action/upload-sarif"))
    for step in (save, upload):
        assert step["if"].startswith("github.event_name != 'pull_request' && ")
    (required,) = (step for step in steps if "exit 1" in step.get("run", ""))
    assert steps.index(required) < steps.index(scan)
    for event, database, fails in (
        ("pull_request", "false", True),
        ("pull_request", "true", False),
        ("push", "false", False),
    ):
        context = {
            "github": {"event_name": event},
            "steps": {"install-grype": {"outputs": {"database": database}}},
        }
        assert evaluate_expression(required["if"], context) is fails
