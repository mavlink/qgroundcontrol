"""Download published tiles, to validate what clients get rather than a local build."""

from __future__ import annotations

import time
from concurrent.futures import ThreadPoolExecutor
from typing import TYPE_CHECKING

from common.net import fetch_bytes

from .jobs import TILES_DIR, completed_jobs, done_marker, done_markers, mark_done, tile_path
from .tilemath import job_tile_keys
from .upload import PUBLIC_URL, validate_prefix

if TYPE_CHECKING:
    from collections.abc import Callable, Sequence
    from pathlib import Path

    from .tilemath import TileKey

FETCHED_STATUS = "fetched"
# Where a directory's tiles were fetched from, written before the first download.
SOURCE_NAME = "_fetched_from"
FETCH_TIMEOUT_S = 30.0


def tiles_url(prefix: str | None) -> str:
    validate_prefix(prefix)
    return "/".join(part for part in (PUBLIC_URL, prefix, TILES_DIR) if part)


def _fetch_tile(url: str) -> bytes:
    return fetch_bytes(url, timeout=FETCH_TIMEOUT_S)


def fetch_jobs(
    out: Path,
    jobs: Sequence[TileKey],
    prefix: str | None,
    workers: int,
    fetch: Callable[[str], bytes] = _fetch_tile,
) -> list[str]:
    """Download the z13 tiles of *jobs* into *out* and mark each job done; returns problems.

    *out* then reads as a build of those jobs, for ``validate``. A job is marked only once
    every one of its tiles is there, and is downloaded again on every run: its tiles may have
    been republished since. A directory holding other tiles is refused, whether generated or
    fetched from another prefix, with or without a completed job: fetched tiles must not end
    up in a build, nor those of one prefix among another's.
    """
    base = tiles_url(prefix)
    source = out / SOURCE_NAME
    if source.is_file():
        fetched_from = source.read_text(encoding="utf-8").strip()
        if fetched_from != base:
            raise ValueError(f"{out} holds tiles fetched from {fetched_from}, not {base}")
    elif (out / TILES_DIR).exists() or done_markers(out):
        raise ValueError(f"{out} holds tiles that were not fetched; fetch into its own directory")
    else:
        out.mkdir(parents=True, exist_ok=True)
        source.write_text(f"{base}\n", encoding="utf-8")
    # Jobs generated into a fetched directory since: validate would take them for published.
    generated = [job for job, status in completed_jobs(out).items() if status != FETCHED_STATUS]
    if generated:
        raise ValueError(f"{out} holds generated jobs, such as {min(generated)}")
    problems: list[str] = []
    start = time.monotonic()

    def download(key: TileKey) -> str | None:
        try:
            data = fetch(f"{base}/{key.z}/{key.x}/{key.y}.png")
        except (OSError, RuntimeError) as error:
            return f"{key}: {error}"
        path = tile_path(out, key)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return None

    with ThreadPoolExecutor(max_workers=workers) as pool:
        for index, job in enumerate(jobs, start=1):
            done_marker(out, job).unlink(missing_ok=True)
            failed = [problem for problem in pool.map(download, job_tile_keys(job)) if problem]
            problems += failed
            if not failed:
                mark_done(out, job, FETCHED_STATUS)
            result = f"{len(failed)} tile(s) not fetched" if failed else "fetched"
            elapsed = time.monotonic() - start
            print(f"[{index}/{len(jobs)} {elapsed:7.1f}s] job {job}: {result}", flush=True)
    return problems
