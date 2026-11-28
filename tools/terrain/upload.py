"""Upload generated tiles to the private qgc-terrain-assets bucket (served by CloudFront).

Production tiles live at the bucket root; test uploads go under a single-segment prefix. Every
target is mutable: a fix overwrites tiles in place, CloudFront is invalidated, and only then is
``tilejson.json`` uploaded with the new data version that clients key their caches on.
"""

from __future__ import annotations

import hashlib
import json
import re
import subprocess
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from typing import TYPE_CHECKING

from .jobs import (
    IN_FLIGHT_PER_WORKER,
    PROGRESS_INTERVAL_S,
    TILES_DIR,
    bounded_completion,
    check_passed_marker,
    done_markers,
    periodic_progress,
    print_line,
    spawned_pool,
)
from .metadata import TILEJSON_NAME, write_metadata
from .tilemath import JOB_ZOOM

if TYPE_CHECKING:
    from collections.abc import Callable
    from concurrent.futures import Executor
    from pathlib import Path

    from .metadata import MetadataFile, Notice

BUCKET = "qgc-terrain-assets"
DISTRIBUTION_ID = "E2AZ33YAOTUR6"
PUBLIC_URL = "https://terrain.assets.qgroundcontrol.com"
TILE_CACHE_CONTROL = "public, max-age=86400"
METADATA_CACHE_CONTROL = "public, max-age=300"
_PREFIX = re.compile(r"[a-z0-9][a-z0-9._-]*")
_DATA_VERSION = re.compile(r"\d+\.\d+\.\d+")
MAX_LISTED_FAILURES = 20


def validate_prefix(prefix: str | None) -> None:
    """None is production (the bucket root); test prefixes are one lowercase path segment."""
    if prefix is None:
        return
    if not _PREFIX.fullmatch(prefix):
        raise ValueError(f"Invalid prefix {prefix!r}: use a single lowercase path segment")
    if prefix == TILES_DIR:
        raise ValueError(f"Prefix {prefix!r} would nest inside the production tile tree")


def validate_data_version(version: str) -> None:
    if not _DATA_VERSION.fullmatch(version):
        raise ValueError(f"Invalid data version {version!r}: use MAJOR.MINOR.PATCH")


def _version_key(version: str) -> tuple[int, ...]:
    validate_data_version(version)
    return tuple(int(part) for part in version.split("."))


def check_version_increases(new: str, published: str | None) -> None:
    """Clients only refresh their caches when the version changes, so it must always rise."""
    if published is not None and _version_key(new) <= _version_key(published):
        raise ValueError(
            f"--data-version {new} must be higher than the published version {published}"
        )


def check_complete_build(out: Path, expected_jobs: int = 1 << (2 * JOB_ZOOM)) -> None:
    """Production only takes full, checked builds: overviews of a partial build are mostly sea
    level, and only a passing whole-build check covers every tile."""
    markers = done_markers(out)
    if len(markers) != expected_jobs:
        raise ValueError(
            f"Production needs every z{JOB_ZOOM} job: {len(markers)} of {expected_jobs} completed"
        )
    root_tile = out / TILES_DIR / "0" / "0" / "0.png"
    if not root_tile.is_file():
        raise ValueError("Run overviews before a production upload")
    if root_tile.stat().st_mtime < max(marker.stat().st_mtime for marker in markers):
        raise ValueError("Overviews are older than the newest job; rerun overviews")
    passed = check_passed_marker(out)
    if not passed.is_file():
        raise ValueError("Run check before a production upload")
    if passed.stat().st_mtime < root_tile.stat().st_mtime:
        raise ValueError("The build changed after the last passing check; rerun check")


def _key_path(prefix: str | None, name: str | None) -> str:
    return "/".join(part for part in (prefix, name) if part)


def _aws_options(profile: str | None) -> list[str]:
    return ["--profile", profile] if profile else []


def _s3_options(profile: str | None, dryrun: bool) -> list[str]:
    return ["--no-progress", *_aws_options(profile), *(["--dryrun"] if dryrun else [])]


def tile_directories(out: Path) -> list[str]:
    """Every ``<zoom>/<x>`` directory of the tile tree: what one sync process uploads."""
    return sorted(
        f"{zoom.name}/{column.name}"
        for zoom in (out / TILES_DIR).iterdir()
        if zoom.is_dir()
        for column in zoom.iterdir()
        if column.is_dir()
    )


def sync_command(
    out: Path,
    prefix: str | None,
    *,
    mirror: bool,
    profile: str | None,
    dryrun: bool,
    directory: str | None = None,
) -> list[str]:
    """Tile sync of the whole tree, or of one of its *tile_directories*.

    Deletes remote tiles missing locally only with *mirror*, never in production.
    """
    validate_prefix(prefix)
    if mirror and prefix is None:
        raise ValueError("--mirror is only for test prefixes: a partial build would delete tiles")
    # The bucket blocks ACLs, so no --acl; CloudFront reads it through Origin Access Control.
    command = [
        "aws",
        "s3",
        "sync",
        str(out / TILES_DIR / directory) if directory else str(out / TILES_DIR),
        f"s3://{BUCKET}/{_key_path(prefix, _key_path(TILES_DIR, directory))}",
        "--exclude",
        "*",
        "--include",
        "*.png",
        "--content-type",
        "image/png",
        "--cache-control",
        TILE_CACHE_CONTROL,
    ]
    if mirror:
        command.append("--delete")
    return command + _s3_options(profile, dryrun)


def invalidation_command(prefix: str | None, *, profile: str | None) -> list[str]:
    validate_prefix(prefix)
    return [
        "aws",
        "cloudfront",
        "create-invalidation",
        "--distribution-id",
        DISTRIBUTION_ID,
        "--paths",
        f"/{_key_path(prefix, TILES_DIR)}/*",
        "--query",
        "Invalidation.Id",
        "--output",
        "text",
        *_aws_options(profile),
    ]


def wait_invalidation_command(invalidation_id: str, *, profile: str | None) -> list[str]:
    return [
        "aws",
        "cloudfront",
        "wait",
        "invalidation-completed",
        "--distribution-id",
        DISTRIBUTION_ID,
        "--id",
        invalidation_id,
        *_aws_options(profile),
    ]


def metadata_commands(
    files: list[MetadataFile], prefix: str | None, *, profile: str | None, dryrun: bool
) -> list[list[str]]:
    """Metadata gets short caching so a new data version reaches clients within minutes."""
    validate_prefix(prefix)
    return [
        [
            "aws",
            "s3",
            "cp",
            str(file.path),
            f"s3://{BUCKET}/{_key_path(prefix, file.path.name)}",
            "--content-type",
            file.content_type,
            "--cache-control",
            METADATA_CACHE_CONTROL,
            *_s3_options(profile, dryrun),
        ]
        for file in files
    ]


def published_version(*, profile: str | None) -> str | None:
    """The live production data version, read from S3 (not the CloudFront cache).

    None when nothing, or no version, has been published yet.
    """
    command = ["aws", "s3", "cp", f"s3://{BUCKET}/{TILEJSON_NAME}", "-", *_aws_options(profile)]
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode:
        if "(404)" in result.stderr:
            return None
        raise RuntimeError(f"Could not read the published {TILEJSON_NAME}: {result.stderr.strip()}")
    return json.loads(result.stdout).get("version")


def _run(command: list[str]) -> int:
    print(" ".join(command), flush=True)
    return subprocess.run(command, check=False).returncode


def _sync_tiles(
    out: Path, prefix: str | None, *, mirror: bool, profile: str | None, workers: int
) -> int:
    """Sync the tiles with *workers* ``aws`` processes at once, each on its own tile directory.

    One ``aws s3 sync`` is held to about 600 tiles a second by a single CPU core, so the tree
    is split by directory. A mirror stays one process over the whole tree: only that also
    deletes remote directories that no longer exist locally.

    A failed sync does not stop the others, so one throttled directory costs a rerun of that
    directory, not of the upload; the failures are listed and the first one's status returned.
    Only when every sync of the first batch, *workers* of them, fails (credentials, the bucket)
    are the rest not started.

    The syncs' line per transferred tile (~90M for a full upload) becomes a periodic count.
    Everything else passes through, including failures and warnings, which aws writes to stderr.
    """
    directories: list[str | None] = [None] if mirror else [*tile_directories(out)]

    def command_for(directory: str | None) -> list[str]:
        return sync_command(
            out, prefix, mirror=mirror, profile=profile, dryrun=False, directory=directory
        )

    if mirror:
        print(" ".join(command_for(None)), flush=True)
    else:
        print(
            f"aws s3 sync of {len(directories)} tile directories, {workers} at a time", flush=True
        )
        if directories:
            print(f"The first: {' '.join(command_for(directories[0]))}", flush=True)
    start = time.monotonic()
    count = 0
    count_lock = threading.Lock()

    def sync(directory: str | None) -> int:
        nonlocal count
        command = command_for(directory)
        with subprocess.Popen(command, stdout=subprocess.PIPE, text=True) as process:
            for line in process.stdout or ():
                if line.startswith(("upload: ", "delete: ")):
                    with count_lock:
                        count += 1
                else:
                    print_line(line.rstrip("\n"))
        return process.returncode

    def progress(rate: float) -> str:
        return f"{count} tiles in {time.monotonic() - start:.0f}s; {rate:.0f} tiles/s"

    returncode = 0
    failed: list[str] = []
    with (
        ThreadPoolExecutor(max_workers=workers) as pool,
        periodic_progress(lambda: count, progress, PROGRESS_INTERVAL_S),
    ):

        def sync_all(batch: list[str | None]) -> None:
            nonlocal returncode
            completed = bounded_completion(
                lambda directory: pool.submit(sync, directory), batch, limit=workers
            )
            for directory, future in completed:
                status = future.result()
                if status:
                    returncode = returncode or status
                    failed.append(directory or TILES_DIR)
                    print_line(f"aws s3 sync of {failed[-1]} exited with {status}")

        # The first batch runs to the end on its own: judged while the rest were starting,
        # a quick failure and its replacement could outrun a sync that is working.
        first_batch, rest = directories[:workers], directories[workers:]
        sync_all(first_batch)
        if rest and len(failed) == len(first_batch):
            print_line("Every sync of the first batch failed; not starting the rest")
        else:
            sync_all(rest)
    print(f"[summary] {count} tiles in {time.monotonic() - start:.0f}s", flush=True)
    if failed:
        listed = " ".join(failed[:MAX_LISTED_FAILURES])
        more = len(failed) - MAX_LISTED_FAILURES
        print(
            f"{len(failed)} of {len(directories)} sync(s) failed; rerun upload to retry: {listed}"
            + (f" ... and {more} more" if more > 0 else ""),
            flush=True,
        )
    return returncode


def _directory_prefix(prefix: str | None, directory: str) -> str:
    return f"{_key_path(prefix, _key_path(TILES_DIR, directory))}/"


def list_command(prefix: str | None, directory: str, *, profile: str | None) -> list[str]:
    """Name and ETag of every object of one of the bucket's tile directories."""
    validate_prefix(prefix)
    return [
        "aws",
        "s3api",
        "list-objects-v2",
        "--bucket",
        BUCKET,
        "--prefix",
        _directory_prefix(prefix, directory),
        "--query",
        "Contents[].[Key,ETag]",
        "--output",
        "json",
        *_aws_options(profile),
    ]


def _uploaded_tiles(prefix: str | None, directory: str, profile: str | None) -> dict[str, str]:
    result = subprocess.run(
        list_command(prefix, directory, profile=profile),
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or f"aws exited with {result.returncode}")
    # The listing is everything under the directory. Named by its path below it, an object
    # nested deeper cannot stand in for a tile of the same file name.
    listed = _directory_prefix(prefix, directory)
    # No object under the prefix leaves the query nothing to select: aws prints null.
    return {
        key.removeprefix(listed): etag.strip('"') for key, etag in json.loads(result.stdout) or []
    }


def _built_tiles(out: Path, directory: str) -> dict[str, str]:
    # Not glob: it passes over a directory it may not read, as if it held no tiles.
    return {
        path.name: hashlib.md5(path.read_bytes(), usedforsecurity=False).hexdigest()
        for path in (out / TILES_DIR / directory).iterdir()
        if path.suffix == ".png"
    }


def _compare_directory(
    out: Path, prefix: str | None, directory: str, profile: str | None
) -> tuple[dict[str, str], dict[str, str]]:
    return _built_tiles(out, directory), _uploaded_tiles(prefix, directory, profile)


def verify_upload(
    out: Path,
    prefix: str | None,
    *,
    profile: str | None,
    workers: int = 1,
    executor_factory: Callable[..., Executor] = spawned_pool,
) -> int:
    """Compare every tile of the build with its object in the bucket; nonzero unless all match.

    ``aws s3 sync`` exiting with 0 is the only word the upload has that the bucket holds the
    build. This lists the bucket, *workers* tile directories at once, and compares each tile's
    MD5 with the object's ETag, which is the MD5 of what a single-part upload stored. Objects
    the build does not have are reported but are not a failure: without ``--mirror`` a test
    prefix keeps the tiles of earlier uploads.

    The directories are compared in processes: hashing millions of small files in threads is
    slower than in one, since opening and hashing each holds the interpreter lock.
    """
    if not (out / TILES_DIR).is_dir():
        raise ValueError(f"No tiles found under {out / TILES_DIR}")
    validate_prefix(prefix)
    directories = tile_directories(out)
    target = f"s3://{BUCKET}/{_key_path(prefix, TILES_DIR)}"
    print(f"Comparing {len(directories)} tile directories with {target}", flush=True)
    start = time.monotonic()
    count = 0
    kinds = ("missing", "different", "not in the build")
    totals: dict[str, int] = dict.fromkeys(kinds, 0)
    # The first few of each kind in sorted order, whatever order the directories finish in:
    # a failed upload, or a test prefix with leftovers, can have millions.
    listed: dict[str, list[str]] = {kind: [] for kind in kinds}
    uncompared = 0

    def progress(rate: float) -> str:
        return f"{count} tiles in {time.monotonic() - start:.0f}s; {rate:.0f} tiles/s"

    with (
        executor_factory(max_workers=workers) as pool,
        periodic_progress(lambda: count, progress, PROGRESS_INTERVAL_S),
    ):
        compared = bounded_completion(
            lambda directory: pool.submit(_compare_directory, out, prefix, directory, profile),
            directories,
            limit=workers * IN_FLIGHT_PER_WORKER,
        )
        for directory, future in compared:
            try:
                built, uploaded = future.result()
            except (OSError, RuntimeError, ValueError) as error:
                uncompared += 1
                print_line(f"Could not compare {directory}: {error}")
                continue
            count += len(built)
            found: dict[str, list[str]] = {kind: [] for kind in kinds}
            for name in built.keys() | uploaded.keys():
                if built.get(name) != uploaded.get(name):
                    kind = (
                        "missing"
                        if name not in uploaded
                        else "different"
                        if name in built
                        else "not in the build"
                    )
                    found[kind].append(f"{directory}/{name}")
            for kind, tiles in found.items():
                totals[kind] += len(tiles)
                listed[kind] = sorted(listed[kind] + tiles)[:MAX_LISTED_FAILURES]
    print(f"[summary] {count} tiles in {time.monotonic() - start:.0f}s", flush=True)
    for kind, total in totals.items():
        if total:
            more = total - len(listed[kind])
            print(
                f"{total} {kind}: {' '.join(listed[kind])}"
                + (f" ... and {more} more" if more > 0 else ""),
                flush=True,
            )
    if uncompared:
        print(f"{uncompared} of {len(directories)} directories not compared", flush=True)
    elif not count:
        print(f"No tiles found under {out / TILES_DIR}: nothing was compared", flush=True)
        return 1
    failed = bool(totals["missing"] or totals["different"] or uncompared)
    print(
        "The bucket does not hold this build; rerun upload"
        if failed
        else "Every tile of the build is in the bucket, unchanged",
        flush=True,
    )
    return 1 if failed else 0


def _invalidate(prefix: str | None, profile: str | None) -> int:
    command = invalidation_command(prefix, profile=profile)
    print(" ".join(command), flush=True)
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode:
        print(result.stderr, end="", flush=True)
        return result.returncode
    return _run(wait_invalidation_command(result.stdout.strip(), profile=profile))


def upload(
    out: Path,
    prefix: str | None,
    *,
    data_version: str,
    notice: Notice | None,
    mirror: bool,
    profile: str | None,
    dryrun: bool,
    workers: int = 1,
) -> int:
    """Tiles, then a completed CloudFront invalidation, then metadata with the new version.

    Publishing the version last means a client that sees it can only fetch fixed tiles.
    Production requires a complete build, a version above the published one, and a *notice*:
    clients discard their cached tiles on a new version and must tell users why.
    """
    if not (out / TILES_DIR).is_dir():
        raise ValueError(f"No tiles found under {out / TILES_DIR}")
    validate_prefix(prefix)
    validate_data_version(data_version)
    if notice is None and prefix is None:
        raise ValueError("Production uploads need a notice telling users what changed")
    if notice is not None:
        notice.validate()
    if prefix is None:
        check_complete_build(out)
        check_version_increases(data_version, published_version(profile=profile))
    files = write_metadata(out, PUBLIC_URL, prefix, data_version, notice)
    if dryrun:
        # Its output is the listing of what would be transferred, so it prints in full.
        returncode = _run(sync_command(out, prefix, mirror=mirror, profile=profile, dryrun=True))
    else:
        returncode = _sync_tiles(out, prefix, mirror=mirror, profile=profile, workers=workers)
    if returncode:
        return returncode
    if dryrun:
        print(f"(dryrun) would invalidate /{_key_path(prefix, TILES_DIR)}/* and wait", flush=True)
    else:
        returncode = _invalidate(prefix, profile)
        if returncode:
            return returncode
    for command in metadata_commands(files, prefix, profile=profile, dryrun=dryrun):
        returncode = _run(command)
        if returncode:
            return returncode
    return 0
