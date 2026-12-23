"""Grype and Syft bootstrap: integrity, retry, tool-cache layout and workflow contracts."""

from __future__ import annotations

import io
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

from ..._helpers import get_step, read_github_file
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


def test_grype_brings_its_database_and_retries_the_download(tmp_path, monkeypatch):
    commands = []

    def run(command, **kwargs):
        commands.append(command)
        if len(commands) == 1:
            raise subprocess.CalledProcessError(1, command, stderr="connection reset by peer")
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setattr(installer, "install", lambda tool, pin, cache: cache / tool)
    monkeypatch.setattr("common.proc.time.sleep", lambda seconds: None)
    monkeypatch.setattr("common.proc.subprocess.run", run)
    assert installer.main(["grype", "--tool-cache", str(tmp_path)]) == 0
    assert commands == [[str(tmp_path / "grype"), "db", "update"]] * 2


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
        assert re.search(rf"install_anchore_tool\.py\"? {tool}$", install["run"])
        assert not install.get("continue-on-error", False)
        assert install.get("if") == scan.get("if")
        assert steps.index(install) < steps.index(scan)
        assert scan["with"][f"{tool}-version"] == version


def test_pull_requests_skip_the_scans():
    scans = [
        step
        for _, _, steps in step_groups()
        for step in steps
        if local_action(step) == "scan-image"
    ]
    assert scans
    assert {step["if"] for step in scans} == {"github.event_name != 'pull_request'"}
    assert all(len({"image", "sbom"} & step["with"].keys()) == 1 for step in scans)
    categories = [step["with"]["category"] for step in scans]
    assert len(set(categories)) == len(categories)
