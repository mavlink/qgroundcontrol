"""Output paths, job markers, failure records, progress lines and job scheduling (stdlib only)."""

from __future__ import annotations

import itertools
import multiprocessing
import random
import threading
import time
from concurrent.futures import FIRST_COMPLETED, ProcessPoolExecutor, wait
from contextlib import contextmanager
from pathlib import Path
from typing import TYPE_CHECKING

from .tilemath import JOB_ZOOM, TileKey

if TYPE_CHECKING:
    from collections.abc import Callable, Iterable, Iterator, Mapping, Sequence
    from concurrent.futures import Executor, Future

# Tile tree under a build's output directory and the bucket; a new encoding gets a new root.
TILES_DIR = "terrarium"
OCEAN_STATUS = "ocean"
# Tasks queued per pool worker: enough to keep every worker busy while results are collected.
IN_FLIGHT_PER_WORKER = 4
# Check findings reviewed against the source and accepted, so that a check can pass with them.
ACCEPTED_FINDINGS = Path(__file__).with_name("accepted_findings.txt")
# Seconds between the progress lines of a long generation or upload.
PROGRESS_INTERVAL_S = 60.0


def tile_path(out: Path, key: TileKey) -> Path:
    return out / TILES_DIR / str(key.z) / str(key.x) / f"{key.y}.png"


def done_marker(out: Path, job: TileKey) -> Path:
    return out / "_done" / f"{job.z}_{job.x}_{job.y}"


def failure_record(out: Path, job: TileKey) -> Path:
    """Traceback of the job's last failed attempt; removed once the job succeeds."""
    return out / "_failed" / f"{job.z}_{job.x}_{job.y}"


def job_from_marker(marker: Path) -> TileKey:
    return TileKey(*(int(part) for part in marker.name.split("_")))


def mark_done(out: Path, job: TileKey, status: str) -> None:
    marker = done_marker(out, job)
    marker.parent.mkdir(parents=True, exist_ok=True)
    marker.write_text(status + "\n", encoding="utf-8")


def done_markers(out: Path) -> list[Path]:
    return list((out / "_done").glob("*_*_*"))


def check_passed_marker(out: Path) -> Path:
    """Written by a whole-build check that found no problems; production uploads require it."""
    return out / "_check" / "passed"


def completed_jobs(out: Path) -> dict[TileKey, str]:
    """Completed jobs and the status each was marked with."""
    return {
        job_from_marker(marker): marker.read_text(encoding="utf-8").strip()
        for marker in done_markers(out)
    }


def print_line(text: str) -> None:
    """Print in one write, so a line from the progress thread cannot land inside another."""
    print(f"{text}\n", end="", flush=True)


@contextmanager
def periodic_progress(
    count: Callable[[], int], describe: Callable[[float], str], interval: float
) -> Iterator[None]:
    """Print a ``[progress]`` line every *interval* seconds until the block ends.

    *describe* gets the rate of *count* per second since the previous line. The lines come
    from a thread, so they keep coming while the caller waits on a job or a child process
    that has nothing to report.
    """
    stop = threading.Event()

    def report() -> None:
        last_time, last_count = time.monotonic(), count()
        while not stop.wait(interval):
            now, current = time.monotonic(), count()
            # A coarse clock may not have advanced over a very short interval.
            rate = (current - last_count) / (now - last_time) if now > last_time else 0.0
            print_line(f"[progress] {describe(rate)}")
            last_time, last_count = now, current

    thread = threading.Thread(target=report, daemon=True)
    thread.start()
    try:
        yield
    finally:
        stop.set()
        thread.join()


def spawned_pool(max_workers: int) -> Executor:
    """A process pool whose workers are spawned, never forked.

    Fork is still the Linux default on Python 3.12. A worker forked while the progress thread
    holds a lock (stdout's, while it prints) inherits it locked, and hangs on its next use.
    """
    return ProcessPoolExecutor(
        max_workers=max_workers, mp_context=multiprocessing.get_context("spawn")
    )


def bounded_completion[T, R](
    submit: Callable[[T], Future[R]], items: Iterable[T], limit: int
) -> Iterator[tuple[T, Future[R]]]:
    """Yield ``(item, future)`` as futures complete, keeping at most ``limit`` in flight.

    Submitting every job upfront would hold a future and its arguments for each of the
    ~262k jobs of a global run before the first one finishes.
    """
    if limit < 1:
        raise ValueError("Limit must be positive")
    pending = iter(items)
    running = {submit(item): item for item in itertools.islice(pending, limit)}
    while running:
        done, _ = wait(running, return_when=FIRST_COMPLETED)
        for future in done:
            yield running.pop(future), future
        for item in itertools.islice(pending, len(done)):
            running[submit(item)] = item


def parse_job(text: str) -> TileKey:
    """Parse a ``Z/X/Y`` job key; it must be a valid tile at JOB_ZOOM."""
    try:
        z, x, y = (int(part) for part in text.split("/"))
    except ValueError:
        raise ValueError(f"Job must be Z/X/Y, got {text!r}") from None
    if z != JOB_ZOOM or not (0 <= x < 1 << z and 0 <= y < 1 << z):
        raise ValueError(f"Job {text!r} is not a z{JOB_ZOOM} tile")
    return TileKey(z, x, y)


def select_jobs(
    completed: Mapping[TileKey, str],
    *,
    explicit: Sequence[TileKey] = (),
    sample: int | None = None,
    seed: int = 0,
) -> list[TileKey]:
    """Explicit jobs, a seeded random sample of land jobs, or every completed job.

    Sampling skips ocean jobs: they are one shared sea tile with nothing to compare.
    """
    if explicit:
        missing = sorted(set(explicit) - completed.keys())
        if missing:
            raise ValueError(f"Not completed: {', '.join(str(job) for job in missing)}")
        return sorted(set(explicit))
    if sample is not None:
        if sample < 1:
            raise ValueError("Sample size must be positive")
        land = sorted(job for job, status in completed.items() if status != OCEAN_STATUS)
        if sample >= len(land):
            return land
        return sorted(random.Random(seed).sample(land, sample))
    return sorted(completed)
