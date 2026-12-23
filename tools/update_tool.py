#!/usr/bin/env python3
"""Set a pinned tool's version and SHA-256 digests in .github/build-config.json, or check them.

Renovate changes only the version of these pins. Without a version, the digests of the version
already pinned are written, which completes its pull request. The digests are those the publisher
or GitHub lists for the release; an asset without one is downloaded and hashed. Nothing is written
unless every platform has one. Needs an authenticated gh.
"""

from __future__ import annotations

import argparse
import hashlib
import re
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING, Any

import _bootstrap as _bootstrap
from common.build_config import find_build_config, load_build_config, lookup_dotted
from common.gh_actions import gh_api_json
from common.io import write_json
from common.logging import log_error, log_ok
from common.net import download_file, fetch_bytes
from setup.install_android import jdk_asset
from setup.install_uv import required_version

if TYPE_CHECKING:
    from collections.abc import Callable, Iterable

_UV_SYSTEM = {
    "linux": ("unknown-linux-gnu", "tar.gz"),
    "windows": ("pc-windows-msvc", "zip"),
    "darwin": ("apple-darwin", "tar.gz"),
}
_GO_ARCH = {"x86_64": "amd64", "aarch64": "arm64"}
_TIMEOUT_SECONDS = 60
_CA_BUNDLE_URL = "https://curl.se/ca/cacert-{version}.pem"


@dataclass(frozen=True)
class Pin:
    """Where build-config.json keeps a pin, and the release files that its digests cover."""

    section: str
    # The file name for a version and a key of the pin's sha256 object.
    asset: Callable[[str, str], str]
    tag: str = "v{version}"
    version_field: str = "version"
    # One digest rather than one per platform, when the pin has no sha256 object.
    digest_field: str = "sha256"
    repository: str = ""
    # A checksum list to read in place of GitHub's digests.
    checksums_url: str = ""


def _go_asset(name: str, *, windows: str, other: str) -> Callable[[str, str], str]:
    """Name files such as grype_1.2.3_linux_amd64.tar.gz; *name* ends where the platform starts."""

    def asset(version: str, key: str) -> str:
        system, arch = key.split("-")
        extension = windows if system == "windows" else other
        return f"{name.format(version=version)}_{system}_{_GO_ARCH[arch]}{extension}"

    return asset


def _ccache_asset(version: str, key: str) -> str:
    extension = {"linux": "tar.xz", "windows": "zip", "darwin": "tar.gz"}[key.split("-")[0]]
    return f"ccache-{version}-{key}.{extension}"


def _uv_asset(_version: str, key: str) -> str:
    system, arch = key.split("-")
    target, extension = _UV_SYSTEM[system]
    return f"uv-{arch}-{target}.{extension}"


# The names must be those the installers download: ccache_helper.py, install_anchore_tool.py,
# validate_runner_configs.py, build_profile.py, install_android.py, CreateAppImage.cmake,
# AndroidOpenSSL.cmake and PythonVenv.cmake.
# appimagelint is missing because its only release is rebuilt in place, so its reviewed digest is
# meant to differ from the published one after a rebuild.
PINS = {
    "ccache": Pin("tools.ccache", _ccache_asset),
    "mold": Pin("tools.mold", lambda version, key: f"mold-{version}-{key}-linux.tar.gz"),
    "sccache": Pin(
        "tools.sccache", lambda version, key: f"sccache-v{version}-{key}-unknown-linux-musl.tar.gz"
    ),
    "grype": Pin("tools.grype", _go_asset("grype_{version}", windows=".zip", other=".tar.gz")),
    "syft": Pin("tools.syft", _go_asset("syft_{version}", windows=".zip", other=".tar.gz")),
    "packer": Pin(
        "tools.packer",
        _go_asset("packer_{version}", windows=".zip", other=".zip"),
        checksums_url="https://releases.hashicorp.com/packer/{version}/packer_{version}_SHA256SUMS",
    ),
    "roc": Pin("tools.roc", _go_asset("roc_v{version}", windows=".exe", other="")),
    "clang_build_analyzer": Pin(
        "tools.clang_build_analyzer", lambda _version, _key: "ClangBuildAnalyzer-linux"
    ),
    "jdk": Pin("tools.jdk", jdk_asset, tag="{version}", version_field="tag"),
    # tools/pyproject.toml's required-version is the version.
    "uv": Pin("tools.uv", _uv_asset, tag="{version}", version_field=""),
    "linuxdeploy": Pin(
        "appimage.linuxdeploy",
        lambda _version, key: f"linuxdeploy-{key}.AppImage",
        tag="{version}",
        version_field="tag",
    ),
    "appimagetool": Pin(
        "appimage.appimagetool",
        lambda _version, key: f"appimagetool-{key}.AppImage",
        tag="{version}",
        version_field="tag",
    ),
    "openssl": Pin(
        "android",
        lambda version, _key: f"openssl-{version}.tar.gz",
        tag="openssl-{version}",
        version_field="openssl_version",
        digest_field="openssl_sha256",
        repository="openssl/openssl",
    ),
    "ca_bundle": Pin(
        "gstreamer",
        lambda version, _key: f"cacert-{version}.pem",
        version_field="ca_bundle_url",
        digest_field="ca_bundle_sha256",
        checksums_url=f"{_CA_BUNDLE_URL}.sha256",
    ),
}


def pinned_version(name: str, config: dict[str, Any]) -> str:
    pin = PINS[name]
    if not pin.version_field:
        return required_version()
    value = lookup_dotted(config, pin.section)[pin.version_field]
    if name == "ca_bundle":
        prefix, suffix = _CA_BUNDLE_URL.split("{version}")
        return value.removeprefix(prefix).removesuffix(suffix)
    return value


def pinned_digests(name: str, config: dict[str, Any]) -> dict[str, str]:
    """Return the pin's digests by platform; a pin with a single digest has the platform ''."""
    pin = PINS[name]
    digests = lookup_dotted(config, pin.section)[pin.digest_field]
    return dict(digests) if isinstance(digests, dict) else {"": digests}


def _hash_download(url: str) -> str:
    with tempfile.TemporaryDirectory(prefix="qgc-update-tool-") as temporary:
        path = Path(temporary) / "asset"
        download_file(url, path)
        return hashlib.sha256(path.read_bytes()).hexdigest()


def _listed_digests(url: str) -> dict[str, str]:
    """Read a sha256sum-format checksum list: file name to digest."""
    lines = fetch_bytes(url, timeout=_TIMEOUT_SECONDS).decode().splitlines()
    return {name.lstrip("*"): digest for digest, name in (line.split() for line in lines if line)}


def published_digests(
    name: str, version: str, platforms: Iterable[str], config: dict[str, Any]
) -> dict[str, str]:
    """Return the published SHA-256 of each platform's file; RuntimeError when one is missing."""
    pin = PINS[name]
    if pin.checksums_url:
        url = pin.checksums_url.format(version=version)
        listed = _listed_digests(url)
        downloads: dict[str, str] = {}
    else:
        repository = pin.repository or lookup_dotted(config, pin.section)["repository"]
        tag = pin.tag.format(version=version)
        url = f"https://github.com/{repository}/releases/tag/{tag}"
        assets = gh_api_json(f"repos/{repository}/releases/tags/{tag}")["assets"]
        # GitHub lists no digest for files uploaded before mid-2025.
        listed = {a["name"]: (a.get("digest") or "").removeprefix("sha256:") for a in assets}
        downloads = {a["name"]: a["browser_download_url"] for a in assets}
    digests = {}
    for platform in platforms:
        file = pin.asset(version, platform)
        if file not in listed:
            raise RuntimeError(f"{url} has no {file}")
        digest = listed[file] or _hash_download(downloads[file])
        if not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise RuntimeError(f"{url} lists no SHA-256 for {file}: {digest!r}")
        digests[platform] = digest
    return digests


def check(name: str, config: dict[str, Any]) -> bool:
    """Report whether every digest of the pin is the published one."""
    version = pinned_version(name, config)
    pinned = pinned_digests(name, config)
    published = published_digests(name, version, pinned, config)
    wrong = [platform or "file" for platform in pinned if pinned[platform] != published[platform]]
    if wrong:
        log_error(
            f"{name} {version}: the pinned SHA-256 is not the published one for "
            f"{', '.join(wrong)}. Run: just update-tool {name}"
        )
        return False
    log_ok(f"{name} {version}: {len(pinned)} published SHA-256 digest(s) match")
    return True


def update(name: str, version: str, config: dict[str, Any]) -> None:
    """Set the pin's version and digests in *config*."""
    pin = PINS[name]
    digests = published_digests(name, version, pinned_digests(name, config), config)
    section = lookup_dotted(config, pin.section)
    if pin.version_field:
        is_ca_bundle = name == "ca_bundle"
        section[pin.version_field] = (
            _CA_BUNDLE_URL.format(version=version) if is_ca_bundle else version
        )
    section[pin.digest_field] = digests.get("", digests)


def _version(value: str) -> str:
    # The JDK's version is its tag, such as jdk-21.0.13.1+2.
    if not re.fullmatch(r"(jdk-)?[0-9][0-9A-Za-z.+-]*", value):
        raise argparse.ArgumentTypeError(f"{value!r} is not a version (write it without a 'v')")
    return value


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("name", nargs="?", choices=PINS, help="Pin to update")
    parser.add_argument(
        "version", nargs="?", type=_version, help="New version (default: the pinned one)"
    )
    parser.add_argument(
        "--check", action="store_true", help="Compare the digests of every pin; write nothing"
    )
    args = parser.parse_args(argv)
    if args.check == bool(args.name):
        parser.error("give either a pin to update or --check")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    config_file = find_build_config()
    config = load_build_config(config_file)
    failed = False
    for name in PINS if args.check else [args.name]:
        try:
            if args.check:
                failed |= not check(name, config)
                continue
            version = args.version or pinned_version(name, config)
            if not PINS[name].version_field and version != pinned_version(name, config):
                raise RuntimeError(
                    "set the version in tools/pyproject.toml's required-version first"
                )
            update(name, version, config)
            write_json(config_file, config)
            log_ok(f"Pinned {name} {version} in {config_file}")
        except subprocess.CalledProcessError as error:
            log_error(f"{name}: {(error.stderr or str(error)).strip()}")
            failed = True
        except (OSError, RuntimeError) as error:
            log_error(f"{name}: {error}")
            failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
