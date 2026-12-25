"""Tests for jdk_helper.py."""

from __future__ import annotations

from typing import TYPE_CHECKING
from urllib.error import HTTPError

import pytest
from ci.android import jdk_helper as mod
from ci.android.jdk_helper import RUNNER_PLATFORMS, S3_BUCKET, S3_PREFIX, Jdk

from ..._helpers import get_step, get_steps, load_action, load_workflow, read_github_file

if TYPE_CHECKING:
    from collections.abc import Callable
    from pathlib import Path

PLATFORMS = ("linux-x86_64", "darwin-x86_64", "darwin-aarch64", "windows-x86_64")
JDK = Jdk(
    "adoptium/temurin21-binaries",
    "jdk-21.0.13.1+2",
    "https://mirror.example/jdk",
    {platform: f"{index:064x}" for index, platform in enumerate(PLATFORMS, 1)},
)
LINUX_FILE = "OpenJDK21U-jdk_x64_linux_hotspot_21.0.13.1_2.tar.gz"


@pytest.fixture
def use_jdk(monkeypatch: pytest.MonkeyPatch) -> Callable[..., Jdk]:
    """Return a setter that replaces build-config's JDK pin with JDK, optionally with another repository or mirror URL."""

    def use(repository: str = JDK.repository, mirror_url: str = JDK.mirror_url) -> Jdk:
        jdk = Jdk(repository, JDK.tag, mirror_url, JDK.sha256)
        monkeypatch.setattr(Jdk, "from_config", classmethod(lambda cls: jdk))
        return jdk

    return use


@pytest.fixture
def fetch(monkeypatch: pytest.MonkeyPatch) -> list[str]:
    """Record each download; URLs containing "missing" fail as a 404 would."""
    urls: list[str] = []

    def download_file(url: str, dest: Path, **_kwargs: object) -> None:
        urls.append(url)
        if "missing" in url:
            raise HTTPError(url, 404, "Not Found", None, None)  # type: ignore[arg-type]
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(b"jdk")

    monkeypatch.setattr(mod, "download_file", download_file)
    return urls


def _download(tmp_path: Path, arch: str = "X64") -> int:
    return mod.main(
        ["download", "--runner-os", "Linux", "--runner-arch", arch, "--dest", str(tmp_path)]
    )


def test_pin_has_a_digest_for_each_ci_runner_and_the_mirror_where_ci_uploads() -> None:
    jdk = Jdk.from_config()
    assert set(RUNNER_PLATFORMS.values()) <= set(jdk.sha256)
    # mirror-jdk.yml uploads where build-setup's fallback reads.
    assert jdk.mirror_url == f"https://{S3_BUCKET}.s3.us-west-2.amazonaws.com/{S3_PREFIX}"


def test_urls_follow_adoptium_asset_names() -> None:
    assert JDK.version == "21.0.13.1+2"
    assert JDK.release_url("linux-x86_64") == (
        "https://github.com/adoptium/temurin21-binaries/releases/download/"
        f"jdk-21.0.13.1%2B2/{LINUX_FILE}"
    )
    assert JDK.mirror_file_url("windows-x86_64") == (
        "https://mirror.example/jdk/OpenJDK21U-jdk_x64_windows_hotspot_21.0.13.1_2.zip"
    )
    assert JDK.filename("darwin-aarch64").endswith("_aarch64_mac_hotspot_21.0.13.1_2.tar.gz")


@pytest.mark.parametrize(
    ("repository", "expected"),
    [
        pytest.param(JDK.repository, [0], id="release"),
        pytest.param("adoptium/missing", [0, 1], id="mirror-fallback"),
    ],
)
def test_download_writes_the_archive_for_setup_java(
    use_jdk: Callable[..., Jdk],
    fetch: list[str],
    gh_output: Path,
    tmp_path: Path,
    repository: str,
    expected: list[int],
) -> None:
    jdk = use_jdk(repository)
    assert _download(tmp_path) == 0
    sources = [jdk.release_url("linux-x86_64"), jdk.mirror_file_url("linux-x86_64")]
    assert fetch == [sources[i] for i in expected]
    assert read_github_file(gh_output) == {
        "archive": str(tmp_path / LINUX_FILE),
        "version": "21.0.13.1+2",
    }


def test_download_fails_when_no_source_serves_the_archive(
    use_jdk: Callable[..., Jdk],
    fetch: list[str],
    gh_output: Path,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    use_jdk("adoptium/missing", "https://missing.example")
    assert _download(tmp_path) == 1
    assert len(fetch) == 2
    assert f"Neither the release nor the mirror served {LINUX_FILE}" in capsys.readouterr().out
    assert gh_output.read_text() == ""


def test_download_rejects_a_host_without_a_pinned_jdk(
    use_jdk: Callable[..., Jdk],
    fetch: list[str],
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    use_jdk()
    assert _download(tmp_path, arch="ARM64") == 1
    assert fetch == []
    assert "No JDK is pinned for Linux ARM64 runners" in capsys.readouterr().out


@pytest.mark.parametrize(
    ("argv", "existing", "statuses"),
    [
        pytest.param([], set(), ["uploaded"] * 4, id="upload"),
        pytest.param([], {LINUX_FILE}, ["skipped", *["uploaded"] * 3], id="skip-existing"),
        pytest.param(["--force"], {LINUX_FILE}, ["uploaded"] * 4, id="force"),
        pytest.param(["--dry-run"], {LINUX_FILE}, ["dry-run"] * 4, id="dry-run"),
    ],
)
def test_mirror_uploads_each_missing_archive(
    use_jdk: Callable[..., Jdk],
    monkeypatch: pytest.MonkeyPatch,
    fetch: list[str],
    gh_summary: Path,
    tmp_path: Path,
    argv: list[str],
    existing: set[str],
    statuses: list[str],
) -> None:
    use_jdk()
    uploaded: list[str] = []
    monkeypatch.setattr(
        mod, "s3_object_exists", lambda bucket, key: key.rsplit("/", 1)[-1] in existing
    )
    monkeypatch.setattr(
        mod, "upload_public_file", lambda source, bucket, key: uploaded.append(f"{bucket}/{key}")
    )
    assert mod.main(["mirror", "--work-dir", str(tmp_path), *argv]) == 0
    summary = gh_summary.read_text()
    for platform, status in zip(PLATFORMS, statuses, strict=True):
        assert f"| `{platform}` | `{JDK.filename(platform)}` | {status} |" in summary
        key = f"{S3_BUCKET}/{S3_PREFIX}/{JDK.filename(platform)}"
        assert (key in uploaded) == (status == "uploaded")
        assert (JDK.release_url(platform) in fetch) == (status != "skipped")


def test_mirror_fails_when_the_release_is_missing(
    use_jdk: Callable[..., Jdk],
    monkeypatch: pytest.MonkeyPatch,
    fetch: list[str],
    tmp_path: Path,
) -> None:
    use_jdk("adoptium/missing")
    monkeypatch.setattr(mod, "s3_object_exists", lambda bucket, key: False)
    assert mod.main(["mirror", "--work-dir", str(tmp_path)]) == 1


def test_build_setup_installs_the_downloaded_archive() -> None:
    steps = get_steps(load_action("build-setup"))
    download = get_step(steps, "Download JDK")
    assert (
        download["run"] == 'python3 "${GITHUB_WORKSPACE}/tools/ci/android/jdk_helper.py" download'
    )
    java = get_step(steps, "Setup Java Environment")
    assert steps.index(download) < steps.index(java)
    assert download["if"] == java["if"]
    assert java["with"] == {
        "distribution": "jdkfile",
        "jdk-file": "${{ steps.jdk.outputs.archive }}",
        "java-version": "${{ steps.jdk.outputs.version }}",
    }


def test_mirror_workflow_runs_on_build_config_changes_and_passes_its_inputs() -> None:
    workflow = load_workflow("mirror-jdk.yml")
    assert workflow["on"]["push"] == {
        "branches": ["master"],
        "paths": [".github/build-config.json"],
    }
    steps = get_steps(workflow, "mirror")
    step = get_step(steps, "Mirror archives")
    assert step["run"] == 'python3 "${GITHUB_WORKSPACE}/tools/ci/android/jdk_helper.py" mirror'
    assert step["env"] == {
        "MIRROR_DRY_RUN": "${{ inputs.dry_run }}",
        "MIRROR_FORCE": "${{ inputs.force }}",
    }
    assert get_step(steps, "Configure AWS Credentials")["if"] == "${{ !inputs.dry_run }}"
