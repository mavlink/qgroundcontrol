#!/usr/bin/env python3
"""
Compute GStreamer cache keys and manage CPM cache paths, contents and runner image seeds.

cache_plan.py imports the SDK fingerprint and the cache path setup.

Subcommands:
    gstreamer-build  Fingerprint the inputs of the Linux GStreamer source build
    create-seed     Populate a runner image seed through CMake configuration
    seed-cache      Copy a compatible seed into an empty job cache
    prune-cache     Delete the dependency versions that a configured build replaced
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import TYPE_CHECKING

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.cmake import read_cache_dict
from common.gh_actions import github_cache_path, write_github_output
from common.io import read_json, write_json
from common.tool_version import uv_lock_version
from qgc_tools.configure_inputs import compute_cpm_fingerprint
from setup.gstreamer.config import plugin_options
from setup.install_dependencies._packages import get_debian_packages

if TYPE_CHECKING:
    from collections.abc import Callable

_CPM_SOURCE_DIR_RE = re.compile(r"CPM_PACKAGE_.+_SOURCE_DIR")


def compute_gstreamer_fingerprint(root: Path) -> str:
    """Hash what decides an SDK tree: build-config.json's gstreamer section except the allowlist.

    The plugin allowlist (gstreamer.plugins) only chooses among a tree's plugins at build time.
    """
    config = read_json(root / ".github/build-config.json")
    sdk = {key: value for key, value in config.get("gstreamer", {}).items() if key != "plugins"}
    section = json.dumps(sdk, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(section.encode("utf-8")).hexdigest()


def linux_gstreamer_fingerprint(root: Path) -> str:
    """Unlike a prebuilt SDK, the Linux build compiles just the selected plugins."""
    config = read_json(root / ".github/build-config.json")
    gst = config["gstreamer"]
    debug_plugins = config.get("gstreamer_plugin_policy", {}).get("mock_server_debug", [])
    inputs = {
        "version": gst["version"]["sdk"],
        "options": plugin_options("linux", gst["plugins"], debug_plugins),
        "packages": get_debian_packages("gstreamer_build"),
        "meson": uv_lock_version("meson", lock_path=root / "tools/uv.lock"),
        "ninja": uv_lock_version("ninja", lock_path=root / "tools/uv.lock"),
    }
    return hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()


def prepare_cpm_cache(path_value: str, workspace: Path) -> dict[str, str]:
    """Create the CPM cache and return its absolute CMake and workspace-relative archive paths."""
    cache_path = Path(path_value.replace("\\", "/"))
    cache_path = (workspace / cache_path).resolve()
    cache_path.mkdir(parents=True, exist_ok=True)
    return {
        "CPM_SOURCE_CACHE": cache_path.as_posix(),
        "CPM_CACHE_PATH": github_cache_path(cache_path),
    }


def cache_size(path: Path) -> int:
    return sum(
        item.stat().st_size for item in path.rglob("*") if item.is_file() and not item.is_symlink()
    )


def create_seed(root: Path, qt_root: Path, seed: Path) -> None:
    if seed.exists() and any(seed.iterdir()):
        raise ValueError(f"Refusing to replace an existing CPM seed: {seed}")
    sources = seed / "sources"
    sources.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    env = os.environ | {"QT_ROOT_DIR": str(qt_root), "CPM_SOURCE_CACHE": str(sources)}
    with tempfile.TemporaryDirectory(prefix="qgc-cpm-seed-") as temporary:
        subprocess.run(
            [
                str(qt_root / "bin/qt-cmake"),
                "--preset",
                "Linux",
                "-S",
                str(root),
                "-B",
                temporary,
                "-DQGC_BUILD_TESTING=OFF",
                "-DQGC_STABLE_BUILD=OFF",
                f"-DPython3_EXECUTABLE={sys.executable}",
            ],
            check=True,
            env=env,
        )
    if not any(sources.iterdir()):
        raise ValueError("CMake produced an empty CPM source cache")
    commit = subprocess.run(
        ["git", "-C", str(root), "rev-parse", "HEAD"], check=True, capture_output=True, text=True
    ).stdout.strip()
    manifest = {
        "schema": 1,
        "fingerprint": compute_cpm_fingerprint(root),
        "source_commit": commit,
        "bytes": cache_size(sources),
        "prepare_seconds": round(time.monotonic() - started, 2),
    }
    write_json(seed / "manifest.json", manifest, indent=2)
    print(json.dumps(manifest))


def seed_cache(root: Path, destination: Path, seed: Path) -> bool:
    manifest_path = seed / "manifest.json"
    if not manifest_path.is_file():
        print(f"No preinstalled CPM seed at {seed}")
        return False
    if destination == seed or seed in destination.parents or destination in seed.parents:
        raise ValueError("CPM cache and seed must be separate directories")
    manifest = read_json(manifest_path)
    if not isinstance(manifest, dict):
        raise ValueError("Invalid CPM seed manifest")
    if manifest.get("schema") != 1 or manifest.get("fingerprint") != compute_cpm_fingerprint(root):
        print(
            "Preinstalled CPM seed does not match this checkout; using normal dependency downloads"
        )
        return False
    if destination.exists() and any(destination.iterdir()):
        print("CPM cache already populated; keeping restored sources")
        return False
    sources = seed / "sources"
    if not sources.is_dir() or not any(sources.iterdir()):
        raise ValueError(f"Preinstalled CPM seed has no sources: {seed}")
    started = time.monotonic()
    destination.parent.mkdir(parents=True, exist_ok=True)
    # Copy into a temporary sibling so an interrupted copy cannot become a usable cache.
    with tempfile.TemporaryDirectory(prefix=".qgc-cpm-copy-", dir=destination.parent) as temporary:
        staged = Path(temporary) / "sources"
        shutil.copytree(sources, staged, symlinks=True)
        for item in [staged, *staged.rglob("*")]:
            if not item.is_symlink():
                item.chmod(item.stat().st_mode | 0o200)
        if destination.exists():
            destination.rmdir()
        staged.rename(destination)
    duration = round(time.monotonic() - started, 2)
    print(
        f"Seeded CPM cache: {manifest['bytes']} bytes in {duration}s (prepared in {manifest['prepare_seconds']}s)"
    )
    return True


def _remove_read_only(remove: Callable[[str], object], path: str, _error: BaseException) -> None:
    """Retry a removal that Windows refuses because Git made its object files read-only."""
    Path(path).chmod(stat.S_IWRITE)
    remove(path)


def prune_cpm_cache(build_dir: Path) -> list[str]:
    """Delete the other versions of each package that *build_dir* uses; return what was deleted.

    An archive restored for older declarations holds the versions they named, which would otherwise
    stay in every later archive. A package that the build does not use keeps all its versions.
    """
    entries = read_cache_dict(build_dir / "CMakeCache.txt")
    cache = Path(entries.get("CPM_SOURCE_CACHE") or "")
    if not cache.is_absolute():
        raise ValueError(f"No CPM_SOURCE_CACHE in {build_dir / 'CMakeCache.txt'}")
    used: dict[str, set[str]] = {}
    for name, value in entries.items():
        source = Path(value)
        if _CPM_SOURCE_DIR_RE.fullmatch(name) and source.is_relative_to(cache):
            package, version, *_ = (*source.relative_to(cache).parts, "", "")
            if version:
                used.setdefault(package, set()).add(version)

    pruned = []
    for package, versions in sorted(used.items()):
        for path in sorted((cache / package).iterdir()):
            if path.name in versions or path.is_symlink() or not path.is_dir():
                continue
            shutil.rmtree(path, onexc=_remove_read_only)
            for suffix in (".hash", ".lock"):
                path.with_name(path.name + suffix).unlink(missing_ok=True)
            pruned.append(f"{package}/{path.name}")
    print(f"Pruned {len(pruned)} superseded CPM sources", *pruned, sep="\n  ")
    return pruned


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="CPM helper for CI: GStreamer builds, CPM source pruning and runner image seeds",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("gstreamer-build", help="Fingerprint the Linux GStreamer build inputs")

    create = sub.add_parser(
        "create-seed", help="Configure the image's source revision to preload CPM sources"
    )
    create.add_argument("--root", type=Path, required=True)
    create.add_argument("--qt-root", type=Path, required=True)
    create.add_argument("--seed", type=Path, required=True)
    seed = sub.add_parser(
        "seed-cache", help="Populate an empty cache from a compatible runner image seed"
    )
    seed.add_argument("--root", type=Path, required=True)
    seed.add_argument("--path", type=Path, required=True)
    seed.add_argument("--seed", type=Path, required=True)
    prune = sub.add_parser(
        "prune-cache", help="Delete the dependency versions that a configured build replaced"
    )
    prune.add_argument("--build-dir", type=Path, required=True)

    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)

    try:
        if args.command == "gstreamer-build":
            write_github_output({"fingerprint": linux_gstreamer_fingerprint(Path.cwd())})
        elif args.command == "create-seed":
            create_seed(args.root.resolve(), args.qt_root.resolve(), args.seed.resolve())
        elif args.command == "prune-cache":
            prune_cpm_cache(args.build_dir)
        else:
            seed_cache(args.root.resolve(), args.path.resolve(), args.seed.resolve())
        return 0
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"{args.command} failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
