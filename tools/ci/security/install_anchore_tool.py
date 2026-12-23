#!/usr/bin/env python3
"""Install a pinned, verified Grype or Syft where Anchore's scan and SBOM actions look for it.

Both actions use a copy in the runner tool cache; otherwise they download one without retrying.
Grype's vulnerability database is downloaded here too, because the scan does not retry it either.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.build_config import PinnedRelease, pinned_release
from common.gh_actions import write_github_output
from common.net import fetch_release_member
from common.platform import host_arch, is_macos, is_windows
from common.proc import run_with_retry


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


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("tool", choices=("grype", "syft"))
    parser.add_argument("--tool-cache", type=Path, default=os.environ.get("RUNNER_TOOL_CACHE"))
    args = parser.parse_args(argv)
    if args.tool_cache is None:
        parser.error("--tool-cache or RUNNER_TOOL_CACHE is required")
    pin = pinned_release(args.tool)
    binary = install(args.tool, pin, args.tool_cache)
    if args.tool == "grype":
        # Two attempts fit the workflow steps' five minutes.
        run_with_retry(
            [str(binary), "db", "update"], max_attempts=2, retry_backoff_seconds=10, timeout=120
        )
    write_github_output({"version": pin.version, "cmd": str(binary)})
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
