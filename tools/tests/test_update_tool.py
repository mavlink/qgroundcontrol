"""Tests for tools/update_tool.py."""

from __future__ import annotations

import hashlib
import json
import subprocess
from typing import TYPE_CHECKING, Any

import pytest
import update_tool
from common.build_config import load_build_config
from validate_configs import validate_build_config

from ._helpers import REPO_ROOT

if TYPE_CHECKING:
    from pathlib import Path

CONFIG = load_build_config()


def _digest(name: str) -> str:
    return hashlib.sha256(name.encode()).hexdigest()


@pytest.fixture
def config(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """A copy of the repository's build-config.json for the script to edit."""
    path = tmp_path / "build-config.json"
    path.write_bytes((REPO_ROOT / ".github/build-config.json").read_bytes())
    monkeypatch.setenv("CONFIG_FILE", str(path))
    return path


@pytest.fixture
def releases(monkeypatch: pytest.MonkeyPatch) -> dict[str, dict[str, str | None]]:
    """The files of each release by API path; a file's digest is None when GitHub lists none."""
    served: dict[str, dict[str, str | None]] = {}

    def api(path: str) -> dict[str, Any]:
        if path not in served:
            raise subprocess.CalledProcessError(1, "gh", stderr="gh: Not Found (HTTP 404)")
        return {
            "assets": [
                {
                    "name": name,
                    "digest": digest and f"sha256:{digest}",
                    "browser_download_url": f"https://example.com/{name}",
                }
                for name, digest in served[path].items()
            ]
        }

    monkeypatch.setattr(update_tool, "gh_api_json", api)
    return served


MOLD = "repos/rui314/mold/releases/tags/v9.8.7"
MOLD_FILES = {
    "x86_64": "mold-9.8.7-x86_64-linux.tar.gz",
    "aarch64": "mold-9.8.7-aarch64-linux.tar.gz",
}


def test_every_pin_with_digests_that_renovate_bumps_is_covered() -> None:
    sections = {pin.section for pin in update_tool.PINS.values()}
    tools = {f"tools.{name}" for name, pin in CONFIG["tools"].items() if "sha256" in pin}
    appimage = {
        f"appimage.{n}" for n, pin in CONFIG["appimage"].items() if pin["tag"] != "continuous"
    }
    assert sections == {*tools, *appimage, "android", "gstreamer"}


def test_update_pins_the_version_and_every_digest(config: Path, releases) -> None:
    releases[MOLD] = {name: _digest(name) for name in [*MOLD_FILES.values(), "other.zip"]}
    expected = json.loads(config.read_text(encoding="utf-8"))
    expected["tools"]["mold"] |= {
        "version": "9.8.7",
        "sha256": {arch: _digest(name) for arch, name in MOLD_FILES.items()},
    }

    assert update_tool.main(["mold", "9.8.7"]) == 0

    text = config.read_text(encoding="utf-8")
    assert text == json.dumps(expected, indent=2, ensure_ascii=False) + "\n"
    schema = json.loads((REPO_ROOT / ".github/build-config.schema.json").read_text())
    assert validate_build_config(expected, schema) == []


def test_update_without_a_version_completes_a_renovate_bump(config: Path, releases, capsys) -> None:
    bumped = json.loads(config.read_text(encoding="utf-8"))
    bumped["tools"]["mold"]["version"] = "9.8.7"
    releases[MOLD] = {name: _digest(name) for name in MOLD_FILES.values()}

    assert not update_tool.check("mold", bumped)
    output = capsys.readouterr()
    assert "Run: just update-tool mold" in output.out + output.err

    config.write_text(json.dumps(bumped), encoding="utf-8")
    assert update_tool.main(["mold"]) == 0
    assert update_tool.check("mold", json.loads(config.read_text(encoding="utf-8")))


def test_a_file_without_a_listed_digest_is_hashed(config: Path, releases, monkeypatch) -> None:
    releases[MOLD] = dict.fromkeys(MOLD_FILES.values())
    monkeypatch.setattr(
        update_tool,
        "download_file",
        lambda url, dest: dest.write_bytes(url.rsplit("/")[-1].encode()),
    )
    assert update_tool.main(["mold", "9.8.7"]) == 0
    pin = json.loads(config.read_text(encoding="utf-8"))["tools"]["mold"]
    assert pin["sha256"] == {arch: _digest(name) for arch, name in MOLD_FILES.items()}


@pytest.mark.parametrize("files", [None, [MOLD_FILES["x86_64"]]])
def test_an_incomplete_release_is_not_pinned(config: Path, releases, files) -> None:
    if files is not None:
        releases[MOLD] = {name: _digest(name) for name in files}
    before = config.read_bytes()
    assert update_tool.main(["mold", "9.8.7"]) == 1
    assert config.read_bytes() == before


@pytest.mark.parametrize(
    ("name", "version", "url", "listing", "read"),
    [
        (
            "ca_bundle",
            "2030-01-02",
            "https://curl.se/ca/cacert-2030-01-02.pem.sha256",
            f"{_digest('pem')}  cacert-2030-01-02.pem\n",
            lambda config: (
                config["gstreamer"]["ca_bundle_url"],
                config["gstreamer"]["ca_bundle_sha256"],
            ),
        ),
        (
            "packer",
            "9.8.7",
            "https://releases.hashicorp.com/packer/9.8.7/packer_9.8.7_SHA256SUMS",
            "".join(
                f"{_digest(f'{system}_{arch}')}  packer_9.8.7_{system}_{arch}.zip\n"
                for system in ("linux", "darwin")
                for arch in ("amd64", "arm64")
            ),
            lambda config: (
                config["tools"]["packer"]["version"],
                config["tools"]["packer"]["sha256"]["darwin-aarch64"],
            ),
        ),
    ],
)
def test_publisher_checksum_lists(
    config: Path, monkeypatch, name, version, url, listing, read
) -> None:
    monkeypatch.setattr(
        update_tool, "fetch_bytes", lambda asked, timeout: {url: listing.encode()}[asked]
    )
    assert update_tool.main([name, version]) == 0
    expected = {
        "ca_bundle": ("https://curl.se/ca/cacert-2030-01-02.pem", _digest("pem")),
        "packer": ("9.8.7", _digest("darwin_arm64")),
    }
    updated = json.loads(config.read_text(encoding="utf-8"))
    assert read(updated) == expected[name]
    assert update_tool.pinned_version(name, updated) == version


def test_uv_takes_its_version_from_pyproject(config: Path, releases) -> None:
    version = update_tool.required_version()
    before = json.loads(config.read_text(encoding="utf-8"))["tools"]["uv"]
    files = {update_tool.PINS["uv"].asset(version, key) for key in before["sha256"]}
    assert "uv-aarch64-pc-windows-msvc.zip" in files
    releases[f"repos/astral-sh/uv/releases/tags/{version}"] = {f: _digest(f) for f in files}

    assert update_tool.main(["uv", "99.0.0"]) == 1
    assert update_tool.main(["uv"]) == 0

    updated = json.loads(config.read_text(encoding="utf-8"))["tools"]["uv"]
    assert updated.keys() == before.keys()
    assert updated["sha256"]["linux-x86_64"] == _digest("uv-x86_64-unknown-linux-gnu.tar.gz")


@pytest.mark.parametrize("argv", [[], ["mold", "--check"], ["mold", "v9.8.7"], ["appimagelint"]])
def test_bad_arguments(argv: list[str]) -> None:
    with pytest.raises(SystemExit):
        update_tool.main(argv)
