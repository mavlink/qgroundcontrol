#!/usr/bin/env python3
"""
Cross-compile OpenSSL for one Android ABI as Qt-style libraries (libssl_3.so / libcrypto_3.so).

Faithful to KDAB android_openssl/build_ssl.sh (same Configure flags, ssl_3.patch symver
workaround, SHLIB_VERSION_NUMBER= , 16 KB page alignment, llvm-strip) but pinned to a single
currently-supported OpenSSL version instead of the EOL 3.1 branch KDAB ships.

Driven from cmake/modules/AndroidOpenSSL.cmake. The output directory holds both libraries and their
headers. It appears only once they are complete and report the requested version.

Usage:
    build_android_openssl.py --version 3.5.9 --tarball <path> --ndk <dir> --patch <ssl_3.patch>
                             --arch arm64 --variant asm --output <dir> [--build-dir <dir>]
                             [--api 28]

Requires: perl (always, for OpenSSL's perlasm) and — for the x86/x86_64 *asm* variant — nasm.
arm/arm64 need no extra assembler.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap
from common.logging import log_error, log_info, log_ok

_ARCHS = ("arm64", "arm", "x86_64", "x86")
_LIBRARIES = ("libcrypto_3.so", "libssl_3.so")
_NEEDS_16K = {"arm64", "x86_64"}
_HOST_TOOLCHAINS = ("linux-x86_64", "darwin-x86_64", "darwin-arm64", "linux-x86")


@dataclass(frozen=True)
class Config:
    version: str
    tarball: Path
    ndk: Path
    patch: Path
    output: Path
    build_dir: Path
    api: int
    arch: str
    variant: str
    jobs: int


def find_toolchain(ndk: Path) -> Path:
    """Return the NDK's prebuilt LLVM toolchain bin dir for this host."""
    for host in _HOST_TOOLCHAINS:
        candidate = ndk / "toolchains" / "llvm" / "prebuilt" / host / "bin"
        if candidate.is_dir():
            return candidate
    raise FileNotFoundError(f"No LLVM toolchain under {ndk}/toolchains/llvm/prebuilt")


def run(cmd: list[str], cwd: Path, env: dict[str, str], stdin: int | None = None) -> None:
    log_info(f"  $ {' '.join(cmd)}")
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        env=env,
        stdin=stdin,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout or "")
        raise subprocess.CalledProcessError(proc.returncode, cmd, output=proc.stdout)


def configure_params(arch: str, variant: str, api: int) -> list[str]:
    params = ["no-asm"] if variant == "no-asm" else []
    params += ["shared", f"android-{arch}", "-U__ANDROID_API__", f"-D__ANDROID_API__={api}"]
    if arch in _NEEDS_16K:
        params += ["-Wl,-z,max-page-size=16384", "-Wl,-z,common-page-size=16384"]
    return params


def check_output(directory: Path, version: str) -> None:
    """Raise ValueError unless *directory* holds the libraries and headers of OpenSSL *version*."""
    header = directory / "include/openssl/opensslv.h"
    missing = [str(p) for p in (*(directory / n for n in _LIBRARIES), header) if not p.is_file()]
    if missing:
        raise ValueError(f"Missing {', '.join(missing)}")
    if f"OpenSSL {version} ".encode() not in (directory / "libcrypto_3.so").read_bytes():
        raise ValueError(f"{directory / 'libcrypto_3.so'} is not OpenSSL {version}")
    if f'"{version}"' not in header.read_text(encoding="utf-8"):
        raise ValueError(f"{header} is not from OpenSSL {version}")


def publish(src: Path, output: Path, version: str) -> None:
    """Copy the libraries and headers built in *src*, check them, and rename them to *output*."""
    staging = output.with_name(f"{output.name}.partial-{os.getpid()}")
    try:
        staging.mkdir(parents=True)
        for name in _LIBRARIES:
            shutil.copy2(src / name, staging / name)
        shutil.copytree(
            src / "include/openssl",
            staging / "include/openssl",
            ignore=shutil.ignore_patterns("*.in", "*.def"),
        )
        check_output(staging, version)
        try:
            check_output(output, version)
        except ValueError:
            shutil.rmtree(output, ignore_errors=True)
            staging.rename(output)
        else:
            log_info(f"QGC: Another configure has built {output}")
    finally:
        shutil.rmtree(staging, ignore_errors=True)


def build(cfg: Config, env: dict[str, str]) -> None:
    src = cfg.build_dir
    if src.exists():
        shutil.rmtree(src)
    src.mkdir(parents=True)
    subprocess.run(
        ["tar", "xf", str(cfg.tarball), "-C", str(src), "--strip-components=1"], check=True
    )

    with cfg.patch.open("rb") as patch_fh:
        run(["patch", "-p0"], cwd=src, env=env, stdin=patch_fh.fileno())

    log_info(f"QGC: Configuring OpenSSL {cfg.version} {cfg.variant} {cfg.arch} (API {cfg.api})")
    run(["./Configure", *configure_params(cfg.arch, cfg.variant, cfg.api)], cwd=src, env=env)
    run(["make", "depend"], cwd=src, env=env)
    run(["make", f"-j{cfg.jobs}", "SHLIB_VERSION_NUMBER=", "build_libs"], cwd=src, env=env)
    run(["llvm-strip", "--strip-all", *_LIBRARIES], cwd=src, env=env)

    publish(src, cfg.output, cfg.version)
    shutil.rmtree(src)


def parse_args(argv: list[str] | None = None) -> Config:
    p = argparse.ArgumentParser(description="Cross-compile OpenSSL for Android (Qt-style).")
    p.add_argument("--version", required=True)
    p.add_argument("--tarball", required=True, type=Path)
    p.add_argument("--ndk", required=True, type=Path)
    p.add_argument("--patch", required=True, type=Path)
    p.add_argument("--arch", required=True, choices=_ARCHS)
    p.add_argument("--variant", choices=("asm", "no-asm"), default="asm")
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--build-dir", type=Path, default=Path.cwd() / "openssl-build")
    p.add_argument("--api", type=int, default=23)
    p.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = p.parse_args(argv)
    return Config(
        version=a.version,
        tarball=a.tarball,
        ndk=a.ndk,
        patch=a.patch,
        output=a.output,
        build_dir=a.build_dir,
        api=a.api or 23,
        arch=a.arch,
        variant=a.variant,
        jobs=a.jobs,
    )


def main(argv: list[str] | None = None) -> int:
    cfg = parse_args(argv)
    for label, path in (("tarball", cfg.tarball), ("patch", cfg.patch)):
        if not path.is_file():
            log_error(f"{label} not found: {path}")
            return 1
    if not cfg.ndk.is_dir():
        log_error(f"NDK not found: {cfg.ndk}")
        return 1

    toolchain = find_toolchain(cfg.ndk)
    env = {
        **os.environ,
        "PATH": f"{toolchain}{os.pathsep}{os.environ.get('PATH', '')}",
        "ANDROID_NDK_ROOT": str(cfg.ndk),
        "ANDROID_NDK_HOME": str(cfg.ndk),
    }

    try:
        build(cfg, env)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        log_error(f"OpenSSL {cfg.version} {cfg.arch}: {error}")
        return 1

    log_ok(f"QGC: OpenSSL {cfg.version} {cfg.arch} libraries built into {cfg.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
