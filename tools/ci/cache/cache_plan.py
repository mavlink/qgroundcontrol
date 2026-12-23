#!/usr/bin/env python3
"""Plan the cache action: save policy, cache scope, keys, and job environment.

`.github/actions/cache` runs this once before restoring anything. It passes its
inputs as INPUT_* variables, plus PR_NUMBER and the hashFiles() digests that key
the caches (COMPILER_CACHE_HASH, MOC_CACHE_HASH, GST_SDK_FILES_HASH). Keys and decisions
go to GITHUB_OUTPUT; the compiler, moc and CPM cache settings and the save keys
read by `save-build-cache` go to GITHUB_ENV.

QGC_COMPILER_CACHE=sccache (the RunsOn sccache pilot) selects sccache when runs-on/action
has exported its S3 bucket: the ccache archive is neither restored nor saved
(QGC_CCACHE_KEY stays empty) and sccache reads and writes S3 objects directly.

A release tag (refs/tags/vX.Y.Z) compiles without a compiler or moc cache: no key restores or
saves one, CCACHE_DISABLE and MOCCACHE_DISABLE make both launchers run the real tool, and cache
directories left in the workspace are removed. The CPM and GStreamer SDK caches stay.
"""

from __future__ import annotations

import argparse
import os
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import append_github_env, gh_warning, write_github_output
from qgc_tools.configure_inputs import compute_cpm_fingerprint
from qgc_tools.release_tag_check import is_release_tag

from ci.cache.build_cache_artifact import CACHE_ROOTS, artifact_name
from ci.cache.cpm_helper import (
    compute_gstreamer_fingerprint,
    prepare_cpm_cache,
)

if TYPE_CHECKING:
    from collections.abc import Mapping

# Events whose compiler/moc snapshots build_cache_artifact.py can match to a trusted producer.
ARTIFACT_EVENTS = frozenset({"pull_request", "push", "schedule", "workflow_dispatch"})
PULL_REQUEST_EVENTS = frozenset({"pull_request", "pull_request_target"})
CCACHE_CONF = Path("tools/configs/ccache.conf")
DEFAULT_CCACHE_MAX_SIZE = "2G"
CPM_MODULES = ".cache/CPM"
# Bump the version when a dependency's checkout shrinks or its directory layout changes. A new
# fingerprint first restores the newest older archive through the restore keys and saves all it
# finds, so content no build reads any more would stay in every later archive.
CPM_KEY_PREFIX = "cpm-sources-v3"
# Configure-check results ride inside the ccache directory, which every leg already restores and
# saves; ccache's cleanup only manages its own hashed subdirectories.
CHECK_RESULT_CACHE_SUBDIR = "qgc-configure-checks"
CHECK_RESULT_KEY_PREFIX = "configure-checks-v1"
# Pull requests skip saving a compiler or moc cache their build missed fewer times than this:
# each save uploads the whole archive. Other events always save.
PR_SAVE_MIN_MISSES = "20"
# A build refreshes every entry it uses, and a restore reads only the newest archive, so a save
# drops what the build did not use. Longer than any job, so no entry of the build itself is that old.
UNUSED_ENTRY_SECONDS = 6 * 60 * 60


@dataclass(frozen=True)
class CacheInputs:
    """The cache action's inputs and the workflow context that selects its caches."""

    host: str
    target: str
    build_type: str
    variant: str = ""
    key_suffix: str = ""
    save_cache: str = "auto"
    event: str = ""
    ref_name: str = ""
    ref_type: str = ""
    pr_number: str = ""
    backend: str = "github"
    run_id: str = ""
    run_attempt: str = ""
    ccache_hash: str = ""
    moccache_hash: str = ""
    gst_files_hash: str = ""
    compiler_cache: str = ""
    sccache_bucket: str = ""
    runner_temp: str = ""
    runner_image: str = ""

    @classmethod
    def from_env(cls, env: Mapping[str, str]) -> CacheInputs:
        return cls(
            host=env.get("INPUT_HOST", ""),
            target=env.get("INPUT_TARGET", ""),
            build_type=env.get("INPUT_BUILD_TYPE", ""),
            variant=env.get("INPUT_VARIANT", ""),
            key_suffix=env.get("INPUT_KEY_SUFFIX", ""),
            save_cache=env.get("INPUT_SAVE_CACHE", "auto"),
            event=env.get("GITHUB_EVENT_NAME", ""),
            ref_name=env.get("GITHUB_REF_NAME", ""),
            ref_type=env.get("GITHUB_REF_TYPE", ""),
            pr_number=env.get("PR_NUMBER", ""),
            backend=env.get("QGC_ACTIONS_CACHE_BACKEND", "github"),
            run_id=env.get("GITHUB_RUN_ID", ""),
            run_attempt=env.get("GITHUB_RUN_ATTEMPT", ""),
            ccache_hash=env.get("COMPILER_CACHE_HASH", ""),
            moccache_hash=env.get("MOC_CACHE_HASH", ""),
            gst_files_hash=env.get("GST_SDK_FILES_HASH", ""),
            compiler_cache=env.get("QGC_COMPILER_CACHE", ""),
            sccache_bucket=env.get("SCCACHE_BUCKET", ""),
            runner_temp=env.get("RUNNER_TEMP", ""),
            # GitHub-hosted images export ImageOS/ImageVersion; RunsOn exports its AMI.
            runner_image="-".join(
                value
                for name in ("ImageOS", "ImageVersion", "RUNS_ON_AMI_ID")
                if (value := env.get(name, ""))
            ),
        )


@dataclass(frozen=True)
class CachePlan:
    outputs: dict[str, str]
    env: dict[str, str]


def save_policy(requested: str, event: str) -> str:
    """Resolve `auto`: pull_request_target caches would land in the base branch's scope."""
    if requested != "auto":
        return requested
    return "false" if event == "pull_request_target" else "true"


def scoped_save_policy(requested: str, save: str, event: str, backend: str) -> str:
    """Pull requests on GitHub storage and merge queues restore the default branch's caches.

    This covers the compiler, moc, CPM and GStreamer SDK caches. A pull request's own copies
    would evict shared entries from GitHub's size-limited cache, so there it keeps its compiler
    and moc caches only as a snapshot (saves_snapshot_only); S3 backends keep saving per-PR
    copies. A merge-queue ref is deleted after its run, so nothing could restore what it saved
    on either backend.
    """
    if requested != "auto" or save != "true":
        return save
    if event == "merge_group" or (event == "pull_request" and backend != "s3"):
        return "false"
    return save


def saves_snapshot_only(requested: str, save: str, event: str, backend: str) -> bool:
    """Whether a pull request keeps its compiler and moc caches as a workflow artifact alone.

    Artifacts are outside GitHub's cache quota. Without one, a pull request that changes compile
    flags or a common header compiles from scratch on every push.
    """
    return requested == "auto" and save == "true" and event == "pull_request" and backend != "s3"


def builds_release(ref_type: str, ref_name: str) -> bool:
    """Whether the job builds a release tag, whose packages are compiled from scratch.

    The name is the release tag of qgc_tools.release_tag_check. Change detection has already
    stopped the platform builds of a tag that no Stable* branch contains.
    """
    return ref_type == "tag" and is_release_tag(ref_name)


def discard_local_caches(workspace: Path) -> None:
    """Remove the compiler and moc cache directories a runner kept from an earlier job.

    Hosted and RunsOn runners start with an empty workspace; a runner that persists between
    jobs does not. Docker builds compile into the mounted workspace, so an empty directory
    keeps them cold even in a container started without the CCACHE_DISABLE and MOCCACHE_DISABLE
    that run_docker.py forwards.
    """
    for root in CACHE_ROOTS:
        path = workspace / root
        if path.is_symlink():
            path.unlink()
        elif path.exists():
            shutil.rmtree(path)


def _same(value: str, expected: str) -> bool:
    # These decisions replaced action `if:` conditions, which compare strings case-insensitively.
    return value.lower() == expected.lower()


def _restore_keys(*prefixes: str) -> str:
    return "\n".join(prefix for prefix in prefixes if prefix)


def determine_cache_scope(event_name: str, ref_name: str, pr_number: str = "") -> str:
    """Return the normalized cache scope used by CI."""
    scope = "shared"
    if event_name == "pull_request":
        scope = f"pr-{pr_number or 'unknown'}"
    elif ref_name == "master" and event_name in {"push", "schedule", "workflow_dispatch"}:
        scope = "shared"
    elif event_name == "workflow_dispatch":
        scope = f"manual-{ref_name}"
    elif event_name == "push":
        if ref_name != "master":
            scope = f"branch-{ref_name}"
    else:
        scope = f"{event_name}-{ref_name}"
    return scope.replace("/", "-")


def read_max_size(config: Path) -> str:
    """Return ``max_size`` from ccache.conf, or the 2G default when it is unreadable or unset."""
    try:
        text = config.read_text(encoding="utf-8")
    except OSError as error:
        print(f"Warning: cannot read {config}, using default max_size: {error}", file=sys.stderr)
        return DEFAULT_CCACHE_MAX_SIZE
    for line in text.splitlines():
        key, separator, value = line.partition("=")
        if separator and key.strip() == "max_size" and value.strip():
            return value.strip()
    return DEFAULT_CCACHE_MAX_SIZE


def ci_cache_budget(host: str, build_type: str, variant: str, backend: str, s3_size: str) -> str:
    """Keep large object sets resident without enlarging every GitHub archive."""
    if backend == "s3":
        return s3_size
    if host.startswith("windows") or variant in {"coverage", "sanitizers", "asan", "ubsan", "tsan"}:
        return "3G"
    if build_type == "Debug" or host in {"mac", "macos"}:
        return "2G"
    return "1G"


def ccache_environment(workspace: Path, max_size: str) -> dict[str, str]:
    """Return the standard ccache environment variables for a CI workspace."""
    workspace_path = Path(str(workspace).replace("\\", "/"))
    return {
        "CCACHE_DIR": (workspace_path / ".cache/ccache").as_posix(),
        "CCACHE_BASEDIR": workspace_path.as_posix(),
        "CCACHE_CONFIGPATH": (workspace_path / CCACHE_CONF).as_posix(),
        "CCACHE_MAXSIZE": max_size,
        "CCACHE_NOFILECLONE": "1",
        "QGC_CCACHE_EVICT_OLDER_THAN": f"{UNUSED_ENTRY_SECONDS}s",
    }


def check_result_cache_environment(
    ccache_dir: str, cpm_fingerprint: str, runner_image: str
) -> dict[str, str]:
    """Return the settings that let a fresh configure reuse saved configure-check results.

    CMake fingerprints the toolchain and flags itself. Dependency declarations and the runner
    image's system headers can change a check's outcome without changing either, so they salt it;
    cmake_helper.py adds the installed packages once they are in place.
    """
    return {
        "QGC_CHECK_RESULT_CACHE_DIR": f"{ccache_dir}/{CHECK_RESULT_CACHE_SUBDIR}",
        "QGC_CHECK_RESULT_CACHE_SALT": f"cpm={cpm_fingerprint},image={runner_image}",
    }


def compiler_cache_tool(requested: str, sccache_bucket: str) -> str:
    """Return the compiler cache for this job: ccache unless the sccache pilot can reach S3.

    An ephemeral runner's local sccache cache starts empty, so without runs-on/action's
    bucket the pilot would lose the ccache archive and gain nothing.
    """
    if not _same(requested.strip(), "sccache"):
        return "ccache"
    if not sccache_bucket:
        gh_warning(
            "QGC_COMPILER_CACHE=sccache needs the RunsOn S3 bucket that runs-on/action exports "
            "with `sccache: s3`; using ccache"
        )
        return "ccache"
    return "sccache"


def sccache_environment(workspace: Path, temp: Path, *, writable: bool) -> dict[str, str]:
    """Return the sccache server settings; runs-on/action already exported the S3 location.

    Every branch reads and writes the same S3 prefix, so pull requests only read it.
    """
    return {
        "SCCACHE_BASEDIRS": workspace.absolute().as_posix(),
        # The default 10-minute idle exit would restart the server with zeroed statistics.
        "SCCACHE_IDLE_TIMEOUT": "0",
        "SCCACHE_ERROR_LOG": (temp / "sccache.log").absolute().as_posix(),
        "SCCACHE_LOG": "warn",
        "SCCACHE_S3_RW_MODE": "READ_WRITE" if writable else "READ_ONLY",
    }


def plan_caches(inputs: CacheInputs, workspace: Path) -> CachePlan:
    """Resolve every key and decision, creating the compiler and CPM cache directories.

    A release tag's compiler and moc cache directories are emptied instead.
    """
    host, target, build_type = inputs.host, inputs.target, inputs.build_type
    scope = determine_cache_scope(inputs.event, inputs.ref_name, inputs.pr_number)
    save = save_policy(inputs.save_cache, inputs.event)
    scoped_save = scoped_save_policy(inputs.save_cache, save, inputs.event, inputs.backend)
    release_save = _same(save, "true") and _same(build_type, "Release")
    # Only Release jobs populate the immutable CPM and GStreamer SDK snapshots.
    release_scoped_save = _same(scoped_save, "true") and _same(build_type, "Release")
    dependency_mode = "save" if release_scoped_save else "restore"
    generation = f"{inputs.run_id}-{inputs.run_attempt}"

    variant_suffix = f"-{inputs.variant}" if inputs.variant else ""
    key_suffix = f"-{inputs.key_suffix}" if inputs.key_suffix else ""
    ccache_base = f"ccache-{host}-{target}-{build_type}{variant_suffix}"
    ccache_leg = f"{ccache_base}{key_suffix}"
    ccache_key = f"{ccache_leg}-{scope}-{inputs.ccache_hash}"
    moccache_base = f"moccache-{host}-{target}"
    moccache_leg = f"{build_type}{variant_suffix}{key_suffix}"
    moccache_key = f"{moccache_base}-{scope}-{moccache_leg}-{inputs.moccache_hash}"

    outputs = {
        "ccache_key": f"{ccache_key}-{generation}",
        "ccache_restore_keys": _restore_keys(
            f"{ccache_key}-",
            f"{ccache_leg}-{scope}-",
            f"{ccache_base}-{scope}-",
            f"{ccache_leg}-shared-",
            f"{ccache_base}-shared-",
            f"ccache-{host}-{target}-{build_type}-shared-" if inputs.variant else "",
        ),
        "moccache_key": f"{moccache_key}-{generation}",
        # Another leg's cache holds few entries this one can use, so it comes last.
        "moccache_restore_keys": _restore_keys(
            f"{moccache_key}-",
            f"{moccache_base}-{scope}-{moccache_leg}-",
            f"{moccache_base}-shared-{moccache_leg}-",
            f"{moccache_base}-{scope}-",
            f"{moccache_base}-shared-",
        ),
        "gst_mode": "",
    }

    uncached = builds_release(inputs.ref_type, inputs.ref_name)
    if uncached:
        print(f"Release tag {inputs.ref_name}: compiling without a compiler or moc cache")
        discard_local_caches(workspace)
        outputs.update(
            ccache_key="", ccache_restore_keys="", moccache_key="", moccache_restore_keys=""
        )
        # The sccache pilot's S3 prefix is shared by every branch, so a release leaves it alone.
        tool = "ccache"
    else:
        tool = compiler_cache_tool(inputs.compiler_cache, inputs.sccache_bucket)
    if tool == "sccache":
        # sccache reads and writes S3 objects itself: no ccache archive is restored or saved.
        outputs.update(ccache_key="", ccache_restore_keys="")
        environment = sccache_environment(
            workspace,
            Path(inputs.runner_temp or workspace),
            writable=_same(save, "true") and inputs.event not in PULL_REQUEST_EVENTS,
        )
    else:
        environment = ccache_environment(
            workspace,
            ci_cache_budget(
                host,
                build_type,
                inputs.variant,
                inputs.backend,
                read_max_size(workspace / CCACHE_CONF),
            ),
        )
        Path(environment["CCACHE_DIR"]).mkdir(parents=True, exist_ok=True)
    if uncached:
        # Both launchers stay configured and run the real compiler and moc.
        environment.update(CCACHE_DISABLE="1", MOCCACHE_DISABLE="1")
    environment["QGC_COMPILER_CACHE_TOOL"] = tool

    root = workspace.resolve()
    environment.update(prepare_cpm_cache(CPM_MODULES, workspace))
    fingerprint = compute_cpm_fingerprint(root)
    outputs["check_results_key"] = outputs["check_results_restore_keys"] = ""
    environment["QGC_CHECK_RESULTS_KEY"] = ""
    if tool == "ccache" and not uncached:
        environment.update(
            check_result_cache_environment(
                environment["CCACHE_DIR"], fingerprint, inputs.runner_image
            )
        )
        # A pull request often saves no compiler cache, so one that changes the fingerprint would
        # repeat the checks on every push. Its results are a few KB, so it saves them on their own.
        # Jobs that save no cache, such as the other analysis shards, still restore them.
        if inputs.event == "pull_request":
            check_results_leg = f"{CHECK_RESULT_KEY_PREFIX}-{host}-{target}-{moccache_leg}-{scope}-"
            outputs["check_results_key"] = f"{check_results_leg}{generation}"
            outputs["check_results_restore_keys"] = check_results_leg
            if _same(save, "true"):
                environment["QGC_CHECK_RESULTS_KEY"] = outputs["check_results_key"]
    cpm_base = f"{CPM_KEY_PREFIX}-{host}-{target}{key_suffix}"
    outputs["cpm_mode"] = dependency_mode
    # PRs and branches restore an identical default-branch snapshot instead of saving a copy.
    outputs["cpm_shared_probe"] = str(release_save and not _same(scope, "shared")).lower()
    outputs["cpm_key"] = f"{cpm_base}-{scope}-{fingerprint}"
    outputs["cpm_shared_key"] = f"{cpm_base}-shared-{fingerprint}"
    outputs["cpm_restore_keys"] = _restore_keys(
        f"{cpm_base}-{scope}-",
        f"{cpm_base}-shared-",
        f"{CPM_KEY_PREFIX}-{host}-{target}-{scope}-",
        f"{CPM_KEY_PREFIX}-{host}-{target}-shared-",
    )
    # Desktop Linux builds use the system GStreamer. macOS, Windows, Android and iOS builds download
    # an SDK, and a macOS host builds for nothing else.
    if (
        _same(host, "mac")
        or target.lower().startswith("win")
        or _same(target, "android")
        or _same(target, "ios")
    ):
        outputs["gst_mode"] = dependency_mode
        # Each Android leg extracts only its own ABIs' trees, so legs cannot share a copy.
        sdk_leg = key_suffix if _same(target, "android") else ""
        outputs["gst_key"] = (
            f"gst-sdk-v1-{host}-{target}{sdk_leg}-{compute_gstreamer_fingerprint(root)}"
            f"-{inputs.gst_files_hash}"
        )

    snapshots = (
        tool == "ccache"
        and not uncached
        and inputs.backend != "s3"
        and inputs.event in ARTIFACT_EVENTS
    )
    snapshot_only = snapshots and saves_snapshot_only(
        inputs.save_cache, save, inputs.event, inputs.backend
    )
    if uncached:
        saves_build_cache = "false"
    else:
        saves_build_cache = "true" if snapshot_only else scoped_save

    # Snapshot names leave out the config hashes in the dependency-cache keys: artifacts are
    # found by exact name, and ccache and moccache entries are content-addressed.
    environment.update(
        {
            "QGC_BUILD_CACHE_ARTIFACT": str(snapshots).lower(),
            "QGC_BUILD_CACHE_ARTIFACT_NAME": artifact_name(
                f"{ccache_leg}-{scope}", f"{moccache_base}-{scope}-{moccache_leg}"
            ),
            "QGC_BUILD_CACHE_SHARED_ARTIFACT": artifact_name(
                f"{ccache_leg}-shared", f"{moccache_base}-shared-{moccache_leg}"
            ),
            "MOCCACHE_STATS": "1",
            "QGC_SAVE_BUILD_CACHE": saves_build_cache,
            # Without a key, a failed snapshot upload does not fall back to the dependency cache.
            "QGC_CCACHE_KEY": "" if snapshot_only else outputs["ccache_key"],
            "QGC_MOCCACHE_KEY": "" if snapshot_only else outputs["moccache_key"],
            "QGC_PR_CACHE_SAVE_MIN_MISSES": PR_SAVE_MIN_MISSES,
        }
    )
    return CachePlan(outputs, environment)


def main(argv: list[str] | None = None) -> int:
    argparse.ArgumentParser(description=__doc__).parse_args(argv)
    plan = plan_caches(
        CacheInputs.from_env(os.environ), Path(os.environ.get("GITHUB_WORKSPACE", "."))
    )
    for name, value in {**plan.outputs, **plan.env}.items():
        print(f"{name}={value}".replace("\n", " | "))
    write_github_output(plan.outputs)
    append_github_env(plan.env)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
