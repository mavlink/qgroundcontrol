#!/usr/bin/env python3
"""Install a pinned, verified Grype or Syft where Anchore's scan and SBOM actions look for it.

Both actions use a copy in the runner tool cache; otherwise they download one without retrying.
Grype's vulnerability database is downloaded here too, because the scan does not retry it either.
When Anchore's server fails, the copy that --database holds from an earlier build is used. Without
one the `database` output is false and the scan is skipped: findings never fail a build, so an
outage at Anchore should not keep an image from being published.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from http.client import HTTPException
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.build_config import PinnedRelease, pinned_release
from common.gh_actions import gh_warning, write_github_output
from common.net import download_file, fetch_bytes, fetch_release_member
from common.platform import host_arch, is_macos, is_windows

# The databases that the pinned Grype reads; each day has a new one.
DATABASE_URL = "https://grype.anchore.io/databases/v6"


def install(tool: str, pin: PinnedRelease, tool_cache: Path) -> Path:
    """Install *tool* in @actions/tool-cache's layout and return its binary."""
    system = "windows" if is_windows() else "darwin" if is_macos() else "linux"
    asset_arch, node_arch = {
        "x86_64": ("amd64", "x64"),
        "aarch64": ("arm64", "arm64"),
    }[host_arch()]
    name = f"{tool}.exe" if system == "windows" else tool
    # The actions name the tool after its binary, extension included.
    directory = tool_cache / name / pin.version / node_arch
    binary = directory / name
    complete = directory.with_name(f"{node_arch}.complete")
    if binary.is_file() and complete.is_file():
        return binary

    platform = f"{system}-{host_arch()}"
    if platform not in pin.sha256:
        raise RuntimeError(f"build-config.json pins no {tool} for {platform}")
    extension = "zip" if system == "windows" else "tar.gz"
    url = f"{pin.url}/{tool}_{pin.version}_{system}_{asset_arch}.{extension}"
    with tempfile.TemporaryDirectory(prefix=f"qgc-{tool}-") as temporary:
        source = fetch_release_member(url, pin.sha256[platform], name, Path(temporary))
        source.chmod(0o755)
        subprocess.run([str(source), "version"], check=True, timeout=30)
        directory.mkdir(parents=True, exist_ok=True)
        complete.unlink(missing_ok=True)
        shutil.copy2(source, binary)
        # @actions/tool-cache.find requires this marker next to the arch directory.
        # Publish only after download, digest verification, extraction and execution succeed.
        complete.touch()
    return binary


def _download_database(archive: Path) -> str:
    """Bring *archive* up to Anchore's current database and return that one's SHA-256."""
    listing = json.loads(fetch_bytes(f"{DATABASE_URL}/latest.json", timeout=30))
    digest = str(listing["checksum"]).removeprefix("sha256:")
    # 240 MB, usually within a minute.
    download_file(
        f"{DATABASE_URL}/{listing['path']}", archive, expected_sha256=digest, time_limit=300
    )
    return digest


def prepare_database(grype: Path, archive: Path) -> dict[str, str]:
    """Load Grype's vulnerability database and return the step outputs that describe it.

    *archive* may hold a copy from an earlier build, which is used when Anchore's server fails.
    `digest` is set only for an archive that is known to be current.
    """
    status = [str(grype), "db", "status"]
    if subprocess.run(status, capture_output=True, timeout=60).returncode == 0:
        return {"database": "true"}  # An earlier scan in this job loaded it.
    archive.parent.mkdir(parents=True, exist_ok=True)
    outputs = {}
    try:
        outputs["digest"] = _download_database(archive)
    except (HTTPException, KeyError, OSError, RuntimeError, ValueError) as error:
        if not archive.is_file():
            gh_warning(f"Not scanned: Grype's vulnerability database did not download ({error})")
            return {"database": "false"}
        print(f"Using the saved database, as the current one did not download: {error}")
    try:
        subprocess.run([str(grype), "db", "import", str(archive)], check=True, timeout=300)
        # Fails for a database older than Grype accepts, 5 days.
        subprocess.run(status, check=True, timeout=60)
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
        gh_warning(f"Not scanned: Grype's vulnerability database is not usable ({error})")
        return {"database": "false"}
    return {"database": "true", **outputs}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("tool", choices=("grype", "syft"))
    parser.add_argument("--tool-cache", type=Path, default=os.environ.get("RUNNER_TOOL_CACHE"))
    parser.add_argument("--database", type=Path, help="Grype database archive to use and update")
    args = parser.parse_args(argv)
    if args.tool_cache is None:
        parser.error("--tool-cache or RUNNER_TOOL_CACHE is required")
    pin = pinned_release(args.tool)
    binary = install(args.tool, pin, args.tool_cache)
    outputs = {"version": pin.version, "cmd": str(binary)}
    if args.tool == "grype":
        if args.database is None:
            parser.error("grype needs --database")
        outputs |= prepare_database(binary, args.database)
    write_github_output(outputs)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
