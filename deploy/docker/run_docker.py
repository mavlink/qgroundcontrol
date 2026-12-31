#!/usr/bin/env python3
"""Build a configured Docker variant, run an existing builder image, or run a just recipe in the
Dev Container image."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

from _variants import load_variants
from common.build_presets import LOCAL_PRESETS

BUILD_TYPES = tuple(LOCAL_PRESETS)
REPO_ROOT = Path(__file__).resolve().parents[2]
DEV_IMAGE = "ghcr.io/mavlink/qgc-dev:latest"


def run_image(image: str, build_type: str) -> None:
    source = Path(os.environ.get("SOURCE_DIR", Path.cwd())).resolve()
    build = Path(os.environ.get("BUILD_DIR", source / "build")).resolve()
    build.mkdir(parents=True, exist_ok=True)
    command = [
        "docker",
        "run",
        "--rm",
        "--user",
        f"{os.getuid()}:{os.getgid()}",
        # A mapped UID need not exist in the container's passwd database.
        "--env",
        "HOME=/tmp",
        "--env",
        f"CLEAN_BUILD={os.environ.get('CLEAN_BUILD', '0')}",
        "--env",
        f"JOBS={os.environ.get('JOBS', '')}",
    ]
    # Paths are translated inside the container; only portable cache settings cross this boundary.
    for name in (
        "CCACHE_DISABLE",
        "CCACHE_MAXSIZE",
        "CCACHE_NOFILECLONE",
        "MOCCACHE_DISABLE",
        "MOCCACHE_MAX_SIZE",
        "MOCCACHE_STATS",
        "QGC_CACHE_USE_START",
        "QGC_CHECK_RESULT_CACHE_SALT",
        "QGC_CREATE_APPIMAGE",
    ):
        if name in os.environ:
            command += ["--env", f"{name}={os.environ[name]}"]
    for name in ("QGC_CHECK_RESULT_CACHE_DIR", "QGC_LTO_CACHE_DIR"):
        if directory := os.environ.get(name):
            # CI keeps them inside the checkout, which the container mounts elsewhere.
            relative = Path(directory).resolve().relative_to(source).as_posix()
            command += ["--env", f"{name}=/project/source/{relative}"]
    command += [
        "-v",
        f"{source}:/project/source",
        "-v",
        f"{build}:/project/build",
        image,
        build_type,
    ]
    subprocess.run(command, check=True)


def build_variant(variant_id: str, build_type: str) -> None:
    variant = next(variant for variant in load_variants() if variant["id"] == variant_id)
    image = os.environ.get("IMAGE_NAME", variant["image"])
    command = [
        "docker",
        "build",
        "--file",
        str(REPO_ROOT / "deploy/docker/Dockerfile"),
        "--target",
        variant["target"],
    ]
    for key, value in variant["build_args"].items():
        command += ["--build-arg", f"{key}={value}"]
    subprocess.run([*command, "-t", image, str(REPO_ROOT)], check=True)
    os.environ["SOURCE_DIR"] = str(REPO_ROOT)
    if variant_id == "aarch64":
        os.environ.setdefault("BUILD_DIR", str(REPO_ROOT / "build-aarch64"))
        os.environ.setdefault("JOBS", str(max(1, (os.cpu_count() or 1) // 2)))
    run_image(image, build_type)


def container_engine() -> str:
    """Return docker when its daemon answers, else podman, which needs none."""
    for engine in ("docker", "podman"):
        if not shutil.which(engine):
            continue
        if subprocess.run([engine, "info"], capture_output=True, check=False).returncode == 0:
            return engine
    raise FileNotFoundError("neither Docker (with its daemon running) nor Podman is available")


def run_just(arguments: list[str]) -> int:
    """Run `just` with *arguments* in the Dev Container image, on this checkout.

    The checkout keeps its path, so compiler caches and debug information match the host's. The
    container has its own build directory, Python environment and home, in .cache/container.
    """
    engine = container_engine()
    state = REPO_ROOT / ".cache/container"
    mounts = {REPO_ROOT: REPO_ROOT, state / "home": state / "home"}
    # A worktree's Git directory is in the main checkout.
    common = subprocess.run(
        ["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
        check=True,
    ).stdout.strip()
    if not Path(common).is_relative_to(REPO_ROOT):
        mounts[Path(common)] = Path(common)
    for name in ("build", "tools/.venv"):
        mounts[state / name] = REPO_ROOT / name
        # The engine would create a missing mount point, as root with Docker.
        (REPO_ROOT / name).mkdir(parents=True, exist_ok=True)
    for source in mounts:
        source.mkdir(parents=True, exist_ok=True)
    environment = {
        "HOME": str(state / "home"),
        "QT_QPA_PLATFORM": "offscreen",
        # The image's uv cache and the mounted environment are on different filesystems.
        "UV_LINK_MODE": "copy",
        # The image's environment is read-only and follows the lock file it was built from.
        "QGC_PYTHON_ENV": "",
        **{
            name: os.environ[name]
            for name in ("BUILD_TYPE", "EXCLUDE", "JOBS", "LABELS")
            if name in os.environ
        },
    }
    command = [engine, "run", "--rm", "--init", "--interactive"]
    if sys.stdin.isatty() and sys.stdout.isatty():
        command.append("--tty")
    if engine == "podman":
        command.append("--userns=keep-id")
    # SELinux would otherwise need the checkout relabelled.
    command += ["--user", f"{os.getuid()}:{os.getgid()}", "--security-opt", "label=disable"]
    for name, value in environment.items():
        command += ["--env", f"{name}={value}"]
    for source, target in mounts.items():
        command += ["--volume", f"{source}:{target}"]
    command += ["--workdir", str(REPO_ROOT), os.environ.get("QGC_DEV_IMAGE", DEV_IMAGE)]
    # A login shell reads /etc/profile.d, where the image selects its Qt and tools.
    command += ["bash", "-lc", 'exec just "$@"', "just", *arguments]
    return subprocess.run(command, check=False).returncode


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("build", help="Build and run a repository variant")
    build.add_argument("variant", choices=[variant["id"] for variant in load_variants()])
    build.add_argument("build_type", nargs="?", default="Release", choices=BUILD_TYPES)
    run = commands.add_parser("run", help="Run an existing builder image")
    run.add_argument("image")
    run.add_argument("build_type", nargs="?", default="Release", choices=BUILD_TYPES)
    just = commands.add_parser("just", help="Run a just recipe in the Dev Container image")
    just.add_argument("arguments", nargs=argparse.REMAINDER, help="Recipe and its arguments")
    args = parser.parse_args(argv)
    try:
        if args.command == "build":
            build_variant(args.variant, args.build_type)
        elif args.command == "just":
            return run_just(args.arguments)
        else:
            run_image(args.image, args.build_type)
        return 0
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"Docker build failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
