#!/usr/bin/env python3
"""
Ccache helper for CI: install compiler tools, track cache use and plan build cache saves.

Subcommands:
    install    Install the pinned compiler tools for this runner (ccache; mold on Linux)
    track-use  Prepare a restored ThinLTO cache for telling which entries the build reads
    save-plan  Decide which compiler and moc caches save-build-cache saves, drop their
               unused entries, pack the snapshot artifact, and mark the job's caches saved

The build's cache hit rates are part of the job summary's Build section
(cmake_helper.py build).

Examples:
    ccache_helper.py install
    ccache_helper.py save-plan --min-misses 20
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.build_config import pinned_release
from common.gh_actions import (
    append_github_env,
    append_github_path,
    env_default,
    env_flag,
    gh_warning,
    write_github_output,
)
from common.io import read_json
from common.net import fetch_release_member
from common.platform import host_arch, is_linux, is_macos, is_windows
from common.proc import run_captured
from common.tool_version import probe_version, version_prefix_matches
from moccache.trim import evict_unused
from qgc_tools.compiler_cache import ccache_stats

from ci.cache.build_cache_artifact import pack_snapshot
from ci.cache.cache_plan import CACHE_USE_START

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------

_LINUX_BIN = Path("/usr/local/bin")


def _run(command: list[str]) -> str:
    result = run_captured(command)
    if result.returncode != 0:
        raise RuntimeError(f"{' '.join(command)} failed: {result.stderr.strip()}")
    return result.stdout.strip()


def _on_path(tool: str, version: str) -> bool:
    """Report whether ``tool`` on PATH already has the pinned ``version``."""
    installed = probe_version(tool)
    if installed is None or not version_prefix_matches(installed, version):
        return False
    print(f"{tool} {version} already installed")
    return True


def _install_pinned(url: str, sha256: str, member: str, dest: Path, *, sudo: bool = False) -> Path:
    """Install the ``member`` binary of a SHA-256-verified release archive as ``dest``."""
    with tempfile.TemporaryDirectory() as temp_dir:
        source = fetch_release_member(url, sha256, member, Path(temp_dir))
        if sudo:
            _run(["sudo", "install", "-D", "-m", "0755", str(source), str(dest)])
        else:
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, dest)
            dest.chmod(0o755)
    print(_run([str(dest), "--version"]))
    return dest


def install_compiler_tools(runner_temp: Path | None) -> None:
    """Install this runner's pinned compiler tools and expose them to later steps.

    Linux installs ccache and mold under /usr/local unless the pinned versions are
    already on PATH. macOS and Windows install ccache under ``runner_temp`` and add
    it to PATH.
    """
    arch = host_arch()
    ccache = pinned_release("ccache")
    if is_linux():
        stem = f"ccache-{ccache.version}-linux-{arch}-glibc"
        if not _on_path("ccache", ccache.version):
            _install_pinned(
                f"{ccache.url}/{stem}.tar.xz",
                ccache.sha256[f"linux-{arch}-glibc"],
                f"{stem}/ccache",
                _LINUX_BIN / "ccache",
                sudo=True,
            )
        mold = pinned_release("mold")
        stem = f"mold-{mold.version}-{arch}-linux"
        if not _on_path("mold", mold.version):
            _install_pinned(
                f"{mold.url}/{stem}.tar.gz",
                mold.sha256[arch],
                f"{stem}/bin/mold",
                _LINUX_BIN / "mold",
                sudo=True,
            )
            _run(["sudo", "ln", "-sf", "mold", str(_LINUX_BIN / "ld.mold")])
        return
    if runner_temp is None:
        raise RuntimeError("RUNNER_TEMP is required to install ccache on macOS and Windows")
    if is_macos():
        stem = f"ccache-{ccache.version}-darwin"
        # A dedicated prefix keeps /usr/local/bin (system python3) from shadowing tools/.venv on PATH.
        binary = _install_pinned(
            f"{ccache.url}/{stem}.tar.gz",
            ccache.sha256["darwin"],
            f"{stem}/ccache",
            runner_temp / "ccache" / "bin" / "ccache",
        )
        append_github_env({"QGC_CACHE_PROGRAM": str(binary)})
    elif is_windows():
        stem = f"ccache-{ccache.version}-windows-{arch}"
        binary = _install_pinned(
            f"{ccache.url}/{stem}.zip",
            ccache.sha256[f"windows-{arch}"],
            f"{stem}/ccache.exe",
            runner_temp / stem / "ccache.exe",
        )
    else:
        raise RuntimeError(f"ccache installation is not supported on {sys.platform}")
    append_github_path(str(binary.parent))


# ---------------------------------------------------------------------------
# Save plan
# ---------------------------------------------------------------------------

# `ccache --show-stats` text: "Misses: N / total" (4.5+) or "cache miss N" (older).
_SHOW_STATS_MISSES = re.compile(r"^\s*(?:Misses:|cache miss)\s+(\d+)", re.MULTILINE)


def should_save_cache(event_name: str, misses: int | None, min_misses: int) -> bool:
    """Pull requests skip re-uploading a cache that the build barely changed.

    Every save is a new multi-GB archive, so a handful of new entries does not
    justify it; the next build recompiles them, and once their number reaches
    ``min_misses`` that build saves again. Unknown statistics always save.
    """
    if event_name != "pull_request" or min_misses <= 0 or misses is None:
        return True
    return misses >= min_misses


def ccache_misses(docker_report: Path | None = None) -> int | None:
    """Return this job's ccache misses, or None when unknown.

    Host builds reset the statistics before compiling. Docker builds reset them
    inside the container and record ``ccache --show-stats`` in their report.
    """
    if docker_report is not None:
        try:
            text = read_json(docker_report).get("ccache")
        except (OSError, ValueError, AttributeError):
            return None
        match = _SHOW_STATS_MISSES.search(text) if isinstance(text, str) else None
        return int(match.group(1)) if match else None
    stats = ccache_stats()
    misses = stats.get("cache_miss") if isinstance(stats, dict) else None
    return misses if isinstance(misses, int) else None


def moccache_misses(cache_dir: Path) -> int | None:
    """Return this job's moccache misses from the stats log reset before the build.

    None when the log recorded no moc runs, e.g. when moc ran in a container.
    """
    try:
        text = (cache_dir / "stats.log").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    kinds = [line.split("\t", 1)[0] for line in text.splitlines()]
    misses = sum(kind == "miss" or kind.startswith("miss-") for kind in kinds)
    if not misses and "hit" not in kinds:
        return None
    return misses


def parse_min_misses(value: str) -> int:
    """Parse the threshold; an invalid value disables the gate rather than failing the job."""
    try:
        return int(value.strip() or 0)
    except ValueError:
        print(f"Invalid cache save threshold {value!r}; saving unconditionally", file=sys.stderr)
        return 0


def save_decisions(
    event_name: str, min_misses: int, docker_report: Path | None, moccache_dir: Path
) -> tuple[bool, bool]:
    """Return whether the compiler and moc caches are saved; a failed decision saves both."""
    try:
        decisions = []
        for label, misses in (
            ("compiler", ccache_misses(docker_report)),
            ("moc", moccache_misses(moccache_dir)),
        ):
            save = should_save_cache(event_name, misses, min_misses)
            decisions.append(save)
            if save:
                print(
                    f"Saving the {label} cache (misses: {'unknown' if misses is None else misses})"
                )
            else:
                print(
                    f"Skipping the {label} cache save: {misses} misses, PR threshold {min_misses}"
                )
    except Exception as error:
        gh_warning(f"Cache save decision failed, saving both caches: {error}")
        return True, True
    return decisions[0], decisions[1]


def evict_unused_objects(max_age_seconds: int) -> None:
    """Drop the ccache objects last used longer ago so they are not uploaded again."""
    if shutil.which("ccache") is None:
        return
    result = run_captured(["ccache", "--evict-older-than", f"{max_age_seconds}s"])
    if result.returncode != 0:
        gh_warning(f"Could not evict unused ccache objects: {result.stderr.strip()}")
        return
    print(f"Evicted ccache objects unused for {max_age_seconds}s:\n{result.stdout.strip()}")


def track_lto_use(cache_dir: Path) -> None:
    """Give restored ThinLTO entries an access time that shows whether a link reads them.

    Unpacking an archive sets it to now, as if every entry had just been used. Linux and macOS
    update an access time on a read only when it is not newer than the modification time.
    """
    for entry in cache_dir.glob("llvmcache-*"):
        last_use = entry.stat().st_mtime
        os.utime(entry, (last_use - 1, last_use))


def _records_reads(directory: Path) -> bool:
    """Whether reading a file in directory updates its access time (not on a noatime mount)."""
    with tempfile.TemporaryDirectory(dir=directory) as temporary:
        probe = Path(temporary) / "probe"
        probe.write_bytes(b"x")
        os.utime(probe, (0, 1))
        probe.read_bytes()
        return probe.stat().st_atime > 0


def evict_unused_lto(cache_dir: Path, max_age_seconds: float) -> int:
    """Remove the ThinLTO entries last used more than max_age_seconds ago; return how many.

    The linker marks an entry it reuses by access time alone, which archives do not keep and
    which its own weekly cleanup reads, so the kept entries get it as their modification time.
    """
    if not cache_dir.is_dir() or not _records_reads(cache_dir):
        return 0
    oldest = time.time() - max_age_seconds
    removed = 0
    for entry in cache_dir.glob("llvmcache-*"):
        stat = entry.stat()
        last_use = max(stat.st_atime, stat.st_mtime)
        if last_use < oldest:
            entry.unlink()
            removed += 1
        else:
            os.utime(entry, (last_use, last_use))
    return removed


class SavePlan(NamedTuple):
    artifact_path: str
    ccache_key: str
    moccache_key: str


def plan_save(
    decisions: tuple[bool, bool],
    *,
    ccache_key: str,
    moccache_key: str,
    artifact: bool,
    workspace: Path,
    runner_temp: str | None,
) -> SavePlan:
    """Pack the snapshot artifact if enabled and return the keys of the caches to save.

    save-build-cache uploads the artifact and saves the keyed caches only when that upload
    fails; an empty key skips its cache.
    """
    save_ccache, save_moccache = decisions
    archive = None
    if artifact and (save_ccache or save_moccache):
        archive = pack_snapshot(workspace, runner_temp)
    return SavePlan(
        str(archive) if archive else "",
        ccache_key if save_ccache else "",
        moccache_key if save_moccache else "",
    )


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """Parse command line arguments."""
    parser = argparse.ArgumentParser(
        description="Ccache helper for CI: install compiler tools, track cache use and plan saves",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    sub = parser.add_subparsers(dest="command")

    # -- install -------------------------------------------------------
    inst = sub.add_parser(
        "install", help="Install the pinned compiler tools for this runner (ccache; mold on Linux)"
    )
    inst.add_argument(
        "--runner-temp",
        type=Path,
        default=os.environ.get("RUNNER_TEMP") or None,
        help="macOS/Windows install root (default: $RUNNER_TEMP)",
    )

    # -- track-use -----------------------------------------------------
    track = sub.add_parser(
        "track-use", help="Prepare a restored ThinLTO cache for telling which entries are read"
    )

    # -- save-plan -----------------------------------------------------
    # Defaults come from cache_plan.py's job environment and the action's INPUT_* variables.
    workspace = Path(env_default("GITHUB_WORKSPACE", "."))
    plan = sub.add_parser(
        "save-plan", help="Plan save-build-cache: pack the snapshot and choose cache keys"
    )
    plan.add_argument("--event-name", default=env_default("GITHUB_EVENT_NAME"))
    plan.add_argument(
        "--min-misses",
        default=env_default("QGC_PR_CACHE_SAVE_MIN_MISSES", "0"),
        help="Pull requests save a cache only with at least this many misses (0: always)",
    )
    plan.add_argument(
        "--docker-report",
        type=Path,
        default=env_default("INPUT_DOCKER_REPORT") or None,
        help="Docker build report with the container's ccache stats",
    )
    plan.add_argument("--moccache-dir", type=Path, default=workspace / ".cache" / "moccache")
    for command in (track, plan):
        command.add_argument(
            "--lto-cache-dir",
            type=Path,
            default=env_default("QGC_LTO_CACHE_DIR") or None,
            help="ThinLTO cache whose unused entries a save drops",
        )
    plan.add_argument("--workspace", type=Path, default=workspace)
    plan.add_argument("--ccache-key", default=env_default("QGC_CCACHE_KEY"))
    plan.add_argument("--moccache-key", default=env_default("QGC_MOCCACHE_KEY"))
    plan.add_argument(
        "--artifact",
        action=argparse.BooleanOptionalAction,
        default=env_flag("QGC_BUILD_CACHE_ARTIFACT"),
        help="Pack a snapshot for upload as a workflow artifact",
    )
    plan.add_argument(
        "--use-start",
        type=int,
        default=env_default(CACHE_USE_START) or None,
        help="Drop entries last used before this time (seconds since the epoch) before a save",
    )

    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    """Main entry point."""
    args = parse_args(argv)

    if args.command == "install":
        install_compiler_tools(args.runner_temp)
        return 0

    if args.command == "track-use":
        if args.lto_cache_dir:
            track_lto_use(args.lto_cache_dir)
        return 0

    if args.command == "save-plan":
        decisions = save_decisions(
            args.event_name,
            parse_min_misses(args.min_misses),
            args.docker_report,
            args.moccache_dir,
        )
        if args.use_start:
            age = max(0, int(time.time()) - args.use_start)
            # A Docker build evicts in its container, which has the ccache that wrote the objects.
            if decisions[0] and args.docker_report is None:
                evict_unused_objects(age)
            if decisions[0] and args.lto_cache_dir:
                removed = evict_unused_lto(args.lto_cache_dir, age)
                print(f"Evicted {removed} unused ThinLTO cache entries")
            if decisions[1]:
                removed = evict_unused(args.moccache_dir, age)
                print(f"Evicted {removed} unused moc cache entries")
        plan = plan_save(
            decisions,
            ccache_key=args.ccache_key,
            moccache_key=args.moccache_key,
            artifact=args.artifact,
            workspace=args.workspace,
            runner_temp=env_default("RUNNER_TEMP") or None,
        )
        write_github_output(plan._asdict())
        append_github_env({"QGC_BUILD_CACHE_SAVED": "true"})
        return 0

    print(
        "Error: a subcommand is required (install, track-use, save-plan)",
        file=sys.stderr,
    )
    return 1


if __name__ == "__main__":
    sys.exit(main())
