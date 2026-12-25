#!/usr/bin/env python3
"""Download the Temurin JDK pinned at tools.jdk in build-config.json, or mirror it to QGC's S3 bucket.

``download`` (build-setup, Android builds) fetches this runner's archive from the Adoptium GitHub
release, else from ``mirror_url``, holds either copy to the pinned SHA-256, and writes its path and
Java version to GITHUB_OUTPUT for setup-java's ``jdkfile`` distribution. Neither source is the
Adoptium API that setup-java's ``temurin`` distribution resolves every version through.

``mirror`` (mirror-jdk.yml) copies every pinned archive from the release to
``s3://qgroundcontrol/dependencies/jdk/<filename>``, where ``mirror_url`` serves it, skipping
those already there.
"""

from __future__ import annotations

import argparse
import sys
from dataclasses import dataclass
from http.client import HTTPException
from pathlib import Path
from urllib.parse import quote

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.aws import s3_object_exists, upload_public_file
from common.build_config import load_build_config
from common.gh_actions import (
    env_default,
    env_flag,
    gh_error,
    gh_warning,
    write_github_output,
    write_step_summary,
)
from common.markdown import code_span, md_table, summary_section
from common.net import download_file
from setup.install_android import jdk_asset

S3_BUCKET = "qgroundcontrol"
S3_PREFIX = "dependencies/jdk"
# A slow source should give way to the other well before the job's timeout.
DOWNLOAD_TIME_LIMIT = 600
# RUNNER_OS and RUNNER_ARCH of each Android build host, and its tools.jdk.sha256 key.
RUNNER_PLATFORMS = {
    ("Linux", "X64"): "linux-x86_64",
    ("macOS", "ARM64"): "darwin-aarch64",
    ("Windows", "X64"): "windows-x86_64",
}


@dataclass(frozen=True)
class Jdk:
    """The tools.jdk pin: release tag, mirror and per-platform digests."""

    repository: str
    tag: str
    mirror_url: str
    sha256: dict[str, str]

    @classmethod
    def from_config(cls) -> Jdk:
        pin = load_build_config()["tools"]["jdk"]
        return cls(pin["repository"], pin["tag"], pin["mirror_url"], pin["sha256"])

    @property
    def version(self) -> str:
        return self.tag.removeprefix("jdk-")

    def filename(self, platform: str) -> str:
        return jdk_asset(self.tag, platform)

    def release_url(self, platform: str) -> str:
        tag = quote(self.tag, safe="")
        return f"https://github.com/{self.repository}/releases/download/{tag}/{self.filename(platform)}"

    def mirror_file_url(self, platform: str) -> str:
        return f"{self.mirror_url}/{self.filename(platform)}"


def runner_platform(runner_os: str, runner_arch: str) -> str:
    """Return the tools.jdk.sha256 key of a runner; raise ValueError for a host without one."""
    try:
        return RUNNER_PLATFORMS[(runner_os, runner_arch)]
    except KeyError:
        raise ValueError(f"No JDK is pinned for {runner_os} {runner_arch} runners") from None


def download(jdk: Jdk, platform: str, dest_dir: Path) -> Path:
    """Download *platform*'s archive from the release, else the mirror; raise RuntimeError if neither serves it."""
    dest = dest_dir / jdk.filename(platform)
    for url in (jdk.release_url(platform), jdk.mirror_file_url(platform)):
        try:
            download_file(
                url, dest, expected_sha256=jdk.sha256[platform], time_limit=DOWNLOAD_TIME_LIMIT
            )
        except (HTTPException, OSError, RuntimeError) as exc:
            gh_warning(f"JDK download from {url} failed: {exc}")
            continue
        print(f"Downloaded {url}")
        return dest
    raise RuntimeError(f"Neither the release nor the mirror served {dest.name}")


def mirror(jdk: Jdk, platform: str, work_dir: Path, *, dry_run: bool, force: bool) -> str:
    """Copy *platform*'s archive from the release to S3. Returns a status word for the summary."""
    key = f"{S3_PREFIX}/{jdk.filename(platform)}"
    if not force and not dry_run and s3_object_exists(S3_BUCKET, key):
        print(f"skip (exists): {key}")
        return "skipped"
    local = work_dir / jdk.filename(platform)
    download_file(jdk.release_url(platform), local, expected_sha256=jdk.sha256[platform])
    if dry_run:
        print(f"dry-run: would upload -> s3://{S3_BUCKET}/{key}")
        return "dry-run"
    upload_public_file(local, S3_BUCKET, key)
    print(f"uploaded: s3://{S3_BUCKET}/{key}")
    local.unlink(missing_ok=True)
    return "uploaded"


def _download_main(args: argparse.Namespace, jdk: Jdk) -> int:
    try:
        platform = runner_platform(args.runner_os, args.runner_arch)
        archive = download(jdk, platform, Path(args.dest))
    except (ValueError, RuntimeError) as exc:
        gh_error(str(exc))
        return 1
    write_github_output({"archive": str(archive), "version": jdk.version})
    return 0


def _mirror_main(args: argparse.Namespace, jdk: Jdk) -> int:
    work_dir = Path(args.work_dir)
    work_dir.mkdir(parents=True, exist_ok=True)
    rows = []
    for platform in jdk.sha256:
        try:
            status = mirror(jdk, platform, work_dir, dry_run=args.dry_run, force=args.force)
        except (HTTPException, OSError, RuntimeError) as exc:
            gh_error(f"Failed to mirror {jdk.filename(platform)}: {exc}")
            return 1
        rows.append([code_span(platform), code_span(jdk.filename(platform)), status])
    write_step_summary(
        summary_section(
            "JDK mirror",
            [
                ("Release", jdk.tag),
                ("Destination", code_span(f"s3://{S3_BUCKET}/{S3_PREFIX}/")),
                ("Mode", "dry run" if args.dry_run else "upload"),
            ],
            body=md_table(["Platform", "File", "Status"], rows, markdown=True),
        )
    )
    return 0


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    fetch = commands.add_parser("download", help="Download this runner's JDK archive")
    fetch.add_argument("--runner-os", default=env_default("RUNNER_OS"))
    fetch.add_argument("--runner-arch", default=env_default("RUNNER_ARCH"))
    fetch.add_argument(
        "--dest",
        default=str(Path(env_default("RUNNER_TEMP", "."), "jdk")),
        help="Download directory (default: $RUNNER_TEMP/jdk)",
    )

    upload = commands.add_parser("mirror", help="Copy every pinned JDK archive to S3")
    upload.add_argument(
        "--work-dir",
        default=env_default("RUNNER_TEMP", "."),
        help="Scratch directory for downloads (default: $RUNNER_TEMP, else .)",
    )
    upload.add_argument(
        "--dry-run",
        action="store_true",
        default=env_flag("MIRROR_DRY_RUN"),
        help="Download and verify but do not upload (default: $MIRROR_DRY_RUN)",
    )
    upload.add_argument(
        "--force",
        action="store_true",
        default=env_flag("MIRROR_FORCE"),
        help="Re-upload even if the object already exists (default: $MIRROR_FORCE)",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    jdk = Jdk.from_config()
    if args.command == "download":
        return _download_main(args, jdk)
    return _mirror_main(args, jdk)


if __name__ == "__main__":
    sys.exit(main())
