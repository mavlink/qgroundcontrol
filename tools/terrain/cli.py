"""Command-line interface for terrain tile generation, validation and upload."""

from __future__ import annotations

import argparse
import math
import os
import sys
from pathlib import Path
from typing import TYPE_CHECKING

from .copernicus import load_cells
from .jobs import ACCEPTED_FINDINGS, completed_jobs, parse_job, select_jobs
from .metadata import NOTICE_SEVERITIES
from .tilemath import JOB_ZOOM, MAX_ZOOM, TileKey, all_tiles, tiles_in_bbox

if TYPE_CHECKING:
    from collections.abc import Callable

# Small validation areas: high relief, coastlines, flat plains, each hemisphere, every
# Copernicus longitude-spacing band, a band boundary (60N), GLO-90 gap filling, and the
# antimeridian.
SAMPLE_AREAS: dict[str, tuple[float, float, float, float]] = {
    "alps": (7.6, 45.95, 7.7, 46.0),
    "everest": (86.9, 27.95, 86.95, 28.0),
    "aconcagua": (-70.05, -32.7, -70.0, -32.6),
    "sf-coast": (-122.55, 37.7, -122.4, 37.8),
    "kansas": (-98.5, 38.5, -98.4, 38.6),
    "jotunheimen": (8.25, 61.6, 8.35, 61.65),
    "oslo-60n": (10.7, 59.97, 10.8, 60.03),
    "svalbard": (15.55, 78.2, 15.7, 78.25),
    "aragats": (44.15, 40.5, 44.25, 40.55),
    "armenia-40n": (43.8, 39.97, 43.9, 40.03),
    "caucasus-42n": (44.55, 41.97, 44.65, 42.03),
    # Taveuni (Fiji), crossed by the antimeridian: the jobs either side of 180 degrees.
    "taveuni-180e": (179.85, -16.95, 180.0, -16.75),
    "taveuni-180w": (-180.0, -16.95, -179.85, -16.75),
}


MAX_PRINTED_PROBLEMS = 100


def _source_cache(out: Path) -> Path:
    return out / "_source"


def _int_at_least(minimum: int) -> Callable[[str], int]:
    def integer(text: str) -> int:
        value = int(text)
        if value < minimum:
            raise argparse.ArgumentTypeError(f"must be at least {minimum}, got {value}")
        return value

    return integer


_positive_int = _int_at_least(1)


def _meters(value: float, width: int) -> str:
    return f"{'n/a' if math.isnan(value) else f'{value:.1f}':>{width}}"


def _selected_jobs(args: argparse.Namespace) -> list[TileKey]:
    if args.all:
        return all_tiles(JOB_ZOOM)
    names = sorted(SAMPLE_AREAS) if "all" in (args.area or []) else args.area or []
    boxes = [SAMPLE_AREAS[name] for name in names] + [tuple(box) for box in args.bbox or []]
    if not boxes:
        raise SystemExit("Select tiles with --area, --bbox or --all")
    return sorted({job for box in boxes for job in tiles_in_bbox(*box, JOB_ZOOM)})


def _cmd_generate(args: argparse.Namespace) -> int:
    from .published import SOURCE_NAME

    # generate skips the jobs marked done there, which would leave fetched tiles in a build.
    if (args.out / SOURCE_NAME).exists():
        raise SystemExit(f"{args.out} holds fetched tiles; generate into a directory of its own")

    from .generate import generate

    jobs = _selected_jobs(args)
    cells = load_cells(_source_cache(args.out))
    print(f"{len(jobs)} z{JOB_ZOOM} jobs, {args.workers} workers -> {args.out}", flush=True)
    failures = generate(args.out, jobs, cells, args.workers, args.force, retries=args.retries)
    if failures:
        print(f"{failures} job(s) failed; rerun to retry them")
    return 1 if failures else 0


def _cmd_overviews(args: argparse.Namespace) -> int:
    from .generate import build_overviews

    build_overviews(args.out, args.workers)
    return 0


def _parse_tile(text: str) -> TileKey:
    try:
        z, x, y = (int(part) for part in text.split("/"))
    except ValueError:
        raise argparse.ArgumentTypeError(f"must be Z/X/Y, got {text!r}") from None
    if not (0 <= z <= MAX_ZOOM and 0 <= x < 1 << z and 0 <= y < 1 << z):
        raise argparse.ArgumentTypeError(f"{text!r} is not a tile of z0..z{MAX_ZOOM}")
    return TileKey(z, x, y)


def _validate_findings(args: argparse.Namespace) -> int:
    from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor

    from . import validate

    try:
        checks = validate.check_findings(
            args.out,
            args.tile,
            load_cells(_source_cache(args.out)),
            args.workers,
            ProcessPoolExecutor if args.workers > 1 else ThreadPoolExecutor,
        )
    except FileNotFoundError as error:
        raise SystemExit(f"Not in the build: {error.filename}") from None
    print("Tile pixels behind each check finding vs the heights the source gives them (meters)")
    print(f"{'tile':<16} {'pixels':>6} {'max diff':>9}  finding")
    for check in checks:
        diff = "void" if check.max_abs is None else f"{check.max_abs:.2f}"
        print(f"{check.key!s:<16} {check.pixels:>6} {diff:>9}  {check.text}")
    quiet = sorted(set(args.tile) - {check.key for check in checks})
    if quiet:
        print(f"No finding in: {' '.join(str(key) for key in quiet)}")
    made = [check for check in checks if not check.in_source]
    for check in made:
        print(f"{check.key}: {check.text}: not in the source")
    if not made:
        print(f"Every finding is in the source, within {validate.FINDING_TOLERANCE_M} m")
    return 1 if made else 0


def _cmd_validate(args: argparse.Namespace) -> int:
    from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor

    from . import validate
    from .ardupilot import HgtCells

    if args.tile:
        return _validate_findings(args)
    completed = completed_jobs(args.out)
    if not completed:
        raise SystemExit(f"No completed jobs under {args.out}")
    try:
        explicit = [parse_job(text) for text in args.job or []]
        jobs = select_jobs(completed, explicit=explicit, sample=args.sample_jobs, seed=args.seed)
    except ValueError as error:
        raise SystemExit(str(error)) from None
    cells = load_cells(_source_cache(args.out))
    hgt = HgtCells(args.out / "_reference" / "ardupilot")

    # A single worker validates in this process, like a serial run; more use one process each.
    results: dict[TileKey, validate.JobValidation] = {}
    for index, result in enumerate(
        validate.validate_jobs(
            args.out,
            jobs,
            cells,
            hgt,
            samples=args.samples,
            alignment_tiles=args.alignment_tiles,
            seed=args.seed,
            workers=args.workers,
            executor_factory=ProcessPoolExecutor if args.workers > 1 else ThreadPoolExecutor,
        ),
        start=1,
    ):
        print(
            f"[{index}/{len(jobs)}] job {result.job}: {len(result.problems)} problem(s)",
            file=sys.stderr,
            flush=True,
        )
        if result.tilezen_error is not None:
            print(
                f"job {result.job}: Tilezen check skipped: {result.tilezen_error}",
                file=sys.stderr,
                flush=True,
            )
        results[result.job] = result
    ordered = [results[job] for job in jobs]

    print(f"Decoded z{MAX_ZOOM} pixels vs point-bilinear Copernicus source (meters)")
    print(f"{'job':<12} {'n':>5} {'mean':>7} {'p95':>7} {'max':>8} {'border n':>9} {'border':>7}")
    for source in (result.source for result in ordered if result.source is not None):
        print(
            f"{source.job!s:<12} {source.samples:>5} {source.mean_abs:>7.2f} "
            f"{source.p95_abs:>7.2f} {source.max_abs:>8.2f} {source.border_samples:>9} "
            f"{source.border_mean_abs:>7.2f}"
        )

    print("\nArduPilot AW3D30 (terrain.ardupilot.org SRTM1) on land; diff = ours - ArduPilot")
    print(
        f"{'job':<12} {'land px':>8} {'median':>7} {'med|d|':>7} {'p99|d|':>7} "
        f"{'as sea':>7} {'low>50m*':>8} {'east m':>7} {'north m':>8}"
    )
    for result in ordered:
        if not result.reference_checked:
            continue
        ref = result.reference
        if ref is None:
            print(f"{result.job!s:<12} no ArduPilot land")
            continue
        print(
            f"{result.job!s:<12} {ref.land_pixels:>8} {ref.median_diff:>7.2f} "
            f"{ref.median_abs:>7.2f} {ref.p99_abs:>7.1f} {ref.land_as_sea:>7} "
            f"{ref.grossly_low:>8} {_meters(ref.offset_east_m, 7)} "
            f"{_meters(ref.offset_north_m, 8)}"
        )
    print(f"* on land with slope under {validate.GROSSLY_LOW_MAX_SLOPE}")

    print(f"\nTilezen offset relative to ours on rugged z{MAX_ZOOM} tiles (pixels; informational)")
    print(f"{'tile':<16} {'dx':>6} {'dy':>6} {'bias m':>7}")
    for alignment in (alignment for result in ordered for alignment in result.alignments):
        print(
            f"{alignment.key!s:<16} {alignment.offset_x:>6.2f} {alignment.offset_y:>6.2f} "
            f"{alignment.bias:>7.1f}"
        )

    problems = [problem for result in ordered for problem in result.problems]
    print(f"\nValidated {len(jobs)} of {len(completed)} completed jobs")
    print("\n".join(problems) if problems else "No problems found")
    return 1 if problems else 0


def _cmd_stats(args: argparse.Namespace) -> int:
    from .stats import size_report

    rows = size_report(args.out)
    if not rows:
        raise SystemExit(f"No tiles under {args.out}")
    print(f"{'zoom':>4} {'tiles':>8} {'sea':>9} {'mean B':>9} {'p95 B':>9} {'total MB':>9}")
    for row in rows:
        print(
            f"{row.zoom:>4} {row.count:>8} {row.sea_count:>9} {row.mean_bytes:>9.0f} "
            f"{row.p95_bytes:>9.0f} {row.total_bytes / 1e6:>9.2f}"
        )
    return 0


def _cmd_check(args: argparse.Namespace) -> int:
    from .check import check_build, load_accepted

    try:
        accepted = load_accepted(args.accepted)
    except (OSError, ValueError) as error:
        raise SystemExit(str(error)) from None
    problems = check_build(args.out, args.workers, accepted=accepted)
    for problem in problems[:MAX_PRINTED_PROBLEMS]:
        print(problem)
    if len(problems) > MAX_PRINTED_PROBLEMS:
        print(f"... and {len(problems) - MAX_PRINTED_PROBLEMS} more")
    print(
        f"{len(problems)} problem(s)" if problems else "No problems found; build marked as checked"
    )
    return 1 if problems else 0


def _cmd_diff(args: argparse.Namespace) -> int:
    from .compare import compare_builds

    if args.list:
        with args.list.open("w", encoding="utf-8") as list_file:
            report = compare_builds(args.out, args.against, args.workers, args.top, list_file)
    else:
        report = compare_builds(args.out, args.against, args.workers, args.top)
    print(f"{args.out} vs {args.against}")
    print(
        f"{'zoom':>4} {'identical':>10} {'changed':>9} {'added':>8} {'removed':>8} "
        f"{'unreadable':>10} {'max dz m':>9}"
    )
    for zoom in report.zooms:
        print(
            f"{zoom.zoom:>4} {zoom.identical:>10} {zoom.changed:>9} {zoom.added:>8} "
            f"{zoom.removed:>8} {zoom.unreadable:>10} {zoom.max_change_m:>9.2f}"
        )
    if report.top_changes:
        print(f"\nLargest changes (top {len(report.top_changes)})")
        print(f"{'tile':<16} {'max dz m':>10} {'pixels':>7}")
        for change in report.top_changes:
            change_m = (
                f"{change.max_change_m:>10.2f}"
                if math.isfinite(change.max_change_m)
                else f"{'unreadable':>10}"
            )
            print(f"{change.key!s:<16} {change_m} {change.changed_pixels:>7}")
    if args.list:
        print(f"\n{report.listed} changed or added tile path(s) written to {args.list}")
    if report.failed:
        print("\nNot compared (the counts and any list are incomplete):")
        print("\n".join(report.failed))
    return 1 if report.failed else 0


def _cmd_upload(args: argparse.Namespace) -> int:
    from .metadata import Notice
    from .upload import upload

    if args.notice is None and args.notice_severity is not None:
        raise SystemExit("--notice-severity needs --notice")
    notice = (
        Notice(args.notice_severity or "info", args.notice) if args.notice is not None else None
    )
    try:
        return upload(
            args.out,
            None if args.production else args.prefix,
            data_version=args.data_version,
            notice=notice,
            mirror=args.mirror,
            profile=args.profile,
            dryrun=args.dryrun,
            workers=args.workers,
        )
    except (ValueError, RuntimeError) as error:
        raise SystemExit(str(error)) from None


def _cmd_verify_upload(args: argparse.Namespace) -> int:
    from .upload import verify_upload

    try:
        return verify_upload(
            args.out,
            None if args.production else args.prefix,
            profile=args.profile,
            workers=args.workers,
        )
    except ValueError as error:
        raise SystemExit(str(error)) from None


def _cmd_fetch(args: argparse.Namespace) -> int:
    from .published import FETCHED_STATUS, fetch_jobs

    try:
        if args.job:
            jobs = sorted({parse_job(text) for text in args.job})
        else:
            from .generate import job_cells

            # Land as generate sees it: a job with no source cell is one shared sea tile.
            cells = load_cells(_source_cache(args.out))
            land = [job for job in all_tiles(JOB_ZOOM) if job_cells(job, cells)]
            jobs = select_jobs(
                dict.fromkeys(land, FETCHED_STATUS), sample=args.sample_jobs, seed=args.seed
            )
        problems = fetch_jobs(args.out, jobs, args.prefix, args.workers)
    except ValueError as error:
        raise SystemExit(str(error)) from None
    print("\n".join(problems) if problems else f"Fetched {len(jobs)} job(s) into {args.out}")
    return 1 if problems else 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="terrain_tiles.py", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    def add_command(name: str, help_text: str, handler) -> argparse.ArgumentParser:
        command = commands.add_parser(name, help=help_text)
        command.add_argument("--out", type=Path, required=True, help="Local tile output directory")
        command.set_defaults(handler=handler)
        return command

    generate = add_command(
        "generate", f"Generate z{MAX_ZOOM}..z{JOB_ZOOM} tiles for z{JOB_ZOOM} jobs", _cmd_generate
    )
    generate.add_argument("--area", action="append", choices=[*sorted(SAMPLE_AREAS), "all"])
    generate.add_argument(
        "--bbox", action="append", nargs=4, type=float, metavar=("W", "S", "E", "N")
    )
    generate.add_argument("--all", action="store_true", help=f"Every z{JOB_ZOOM} job (full globe)")
    generate.add_argument("--workers", type=_positive_int, default=os.cpu_count() or 1)
    generate.add_argument("--force", action="store_true", help="Regenerate completed jobs")
    generate.add_argument(
        "--retries",
        type=_int_at_least(0),
        default=0,
        metavar="N",
        help="Rerun failed jobs, and those a crashed worker left unrun, up to N more times, "
        "each after a short pause",
    )

    overviews = add_command(
        "overviews", f"Build z{JOB_ZOOM - 1}..z0 from existing z{JOB_ZOOM} tiles", _cmd_overviews
    )
    overviews.add_argument("--workers", type=_positive_int, default=os.cpu_count() or 1)

    validate = add_command(
        "validate", "Check completed jobs against source and Tilezen", _cmd_validate
    )
    selection = validate.add_mutually_exclusive_group()
    selection.add_argument(
        "--job", action="append", metavar="Z/X/Y", help="Validate this completed job (repeatable)"
    )
    selection.add_argument(
        "--sample-jobs",
        type=int,
        metavar="N",
        help="Validate N random completed land jobs (seeded by --seed); default is every job",
    )
    selection.add_argument(
        "--tile",
        action="append",
        type=_parse_tile,
        metavar="Z/X/Y",
        help="Instead, compare the pixels behind this tile's check findings with the source "
        "(repeatable): what tells a finding in the source from one the generator made",
    )
    validate.add_argument(
        "--samples", type=_positive_int, default=400, help="Source samples per job"
    )
    validate.add_argument("--alignment-tiles", type=int, default=3, help="Tilezen tiles per job")
    validate.add_argument("--seed", type=int, default=0)
    validate.add_argument(
        "--workers",
        type=_positive_int,
        default=1,
        help="Jobs validated at once, each in its own process holding about 1-1.5 GB",
    )

    add_command("stats", "Report tile counts and sizes per zoom", _cmd_stats)

    check = add_command(
        "check",
        "Check every tile (structure, seams, jumps); production uploads require a pass",
        _cmd_check,
    )
    check.add_argument("--workers", type=_positive_int, default=os.cpu_count() or 1)
    check.add_argument(
        "--accepted",
        type=Path,
        default=ACCEPTED_FINDINGS,
        metavar="PATH",
        help="Findings reviewed and accepted, which do not fail the check "
        f"(default: tools/terrain/{ACCEPTED_FINDINGS.name})",
    )

    diff = add_command("diff", "Compare this build (--out) with another, tile by tile", _cmd_diff)
    diff.add_argument("--against", type=Path, required=True, help="The other (older) build")
    diff.add_argument("--top", type=_positive_int, default=20, help="Largest changes to list")
    diff.add_argument("--list", type=Path, help="Write changed and added tile paths to this file")
    diff.add_argument("--workers", type=_positive_int, default=os.cpu_count() or 1)

    upload = add_command(
        "upload",
        "Upload tiles, invalidate CloudFront, then tilejson.json and ATTRIBUTION.txt",
        _cmd_upload,
    )
    target = upload.add_mutually_exclusive_group(required=True)
    target.add_argument("--production", action="store_true", help="Upload to the bucket root")
    target.add_argument("--prefix", help="Upload to this test folder instead of production")
    upload.add_argument(
        "--data-version",
        required=True,
        metavar="X.Y.Z",
        help="tilejson.json version; must change whenever published tiles change",
    )
    upload.add_argument(
        "--notice",
        metavar="TEXT",
        help="What changed, shown to users when QGC discards cached tiles (required for production)",
    )
    upload.add_argument(
        "--notice-severity",
        choices=NOTICE_SEVERITIES,
        help="info (default) or critical: users must act, e.g. re-plan missions or clear "
        "vehicle terrain",
    )
    upload.add_argument(
        "--mirror",
        action="store_true",
        help="Delete remote tiles missing locally (test prefixes only)",
    )
    upload.add_argument(
        "--workers",
        type=_positive_int,
        default=min(16, os.cpu_count() or 1),
        help="aws s3 sync processes at once, each uploading its own tile directory",
    )
    upload.add_argument("--profile", help="AWS CLI profile")
    upload.add_argument("--dryrun", action="store_true")

    verify = add_command(
        "verify-upload",
        "Compare every tile of the build with the bucket, by name and MD5",
        _cmd_verify_upload,
    )
    verified = verify.add_mutually_exclusive_group(required=True)
    verified.add_argument("--production", action="store_true", help="Compare with the bucket root")
    verified.add_argument("--prefix", help="Compare with this test folder instead of production")
    verify.add_argument(
        "--workers",
        type=_positive_int,
        default=min(16, os.cpu_count() or 1),
        help="Tile directories compared at once",
    )
    verify.add_argument("--profile", help="AWS CLI profile")

    fetch = add_command(
        "fetch",
        "Download published jobs into an --out of their own, to validate what clients get",
        _cmd_fetch,
    )
    fetched = fetch.add_mutually_exclusive_group(required=True)
    fetched.add_argument(
        "--job", action="append", metavar="Z/X/Y", help="Fetch this job (repeatable)"
    )
    fetched.add_argument(
        "--sample-jobs",
        type=_positive_int,
        metavar="N",
        help="Fetch N random land jobs (seeded by --seed)",
    )
    fetch.add_argument("--seed", type=int, default=0)
    fetch.add_argument("--prefix", help="Fetch from this test folder instead of production")
    fetch.add_argument("--workers", type=_positive_int, default=16, help="Tiles downloaded at once")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    return args.handler(args)
