"""Hashes of what a CMake configure depends on beyond the settings CMake itself knows.

They key CI's dependency cache and the configure-check results that CI and ``tools/configure.py``
reuse (``cmake/modules/CheckResultCache.cmake``).
"""

from __future__ import annotations

import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

__all__ = [
    "SYSROOT_PACKAGE_LIST",
    "check_result_cache_args",
    "compute_cpm_fingerprint",
    "planned_check_result_cache_args",
    "system_header_digest",
]

INCLUDE_PATH_VARIABLES = ("INCLUDE", "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH")
PACKAGE_INVENTORIES = (
    ("dpkg-query", "-W", "-f=${binary:Package}=${Version}\n"),
    ("rpm", "-qa"),
    ("pacman", "-Q"),
)
HOMEBREW_CELLARS = (Path("/opt/homebrew/Cellar"), Path("/usr/local/Cellar"))
# Where software that no package manager knows about is usually installed.
LOCAL_INSTALL_DIRS = tuple(Path("/usr/local") / name for name in ("include", "lib", "lib64"))
# Written by deploy/docker/install_sysroot_aarch64.py, which extracts the packages: dpkg does not
# list them.
SYSROOT_PACKAGE_LIST = "qgc-packages.txt"

# A dependency declaration outside a comment
_DEPENDENCY_DECLARATION = re.compile(
    rb"^[^#\n]*\b(?:CPMAddPackage|CPMDeclarePackage|CPMFindPackage|FetchContent_Declare)\s*\(",
    re.MULTILINE,
)


def _declares_dependency(path: Path) -> bool:
    try:
        return _DEPENDENCY_DECLARATION.search(path.read_bytes()) is not None
    except OSError:
        return False


def compute_cpm_fingerprint(root: Path) -> str:
    """Hash dependency declarations, option defaults, and source patches.

    Only CMake files that declare a dependency take part, so ordinary build-script
    edits keep the fingerprint and reuse the default branch's source snapshot.
    """
    candidates: list[Path] = []
    for exact in [
        root / "CMakeLists.txt",
        root / "CMakePresets.json",
        root / "cmake/CustomOptions.cmake",
        root / "cmake/modules/CPM.cmake",
        root / "cmake/modules/CPMPatchCache.cmake",
        # Decides which files the checkouts it fetches hold, without declaring a CPM package.
        root / "cmake/modules/GitSparseCheckout.cmake",
        root / ".github/build-config.json",
    ]:
        if exact.exists():
            candidates.append(exact)

    presets = root / "cmake/presets"
    if presets.exists():
        candidates.extend(presets.glob("*.json"))

    for directory in ("cmake", "src", "test"):
        base = root / directory
        if base.exists():
            candidates.extend(base.rglob("*.patch"))
            for pattern in ("CMakeLists.txt", "*.cmake"):
                candidates.extend(
                    path for path in base.rglob(pattern) if _declares_dependency(path)
                )

    dep_files = [path for path in candidates if path.is_file()]

    digest = hashlib.sha256()
    rel_paths = sorted({path.relative_to(root).as_posix() for path in dep_files})
    for rel_path in rel_paths:
        path = root / rel_path
        try:
            content = path.read_bytes()
        except OSError:
            continue
        content = content.replace(b"\r\n", b"\n").replace(
            b"\r", b"\n"
        )  # Windows autocrlf parity for shared CPM keys.
        digest.update(rel_path.encode("utf-8"))
        digest.update(b"\0")
        digest.update(content)
        digest.update(b"\0")
    return digest.hexdigest()


def _package_inventory() -> list[str]:
    """Return every installed system package that a package manager on this host lists."""
    packages: list[str] = []
    # Not only the first tool found: Fedora and Arch may have dpkg installed, with an empty database.
    for command in PACKAGE_INVENTORIES:
        if shutil.which(command[0]):
            result = subprocess.run(command, capture_output=True, text=True, check=False)
            packages += sorted(result.stdout.splitlines())
    for cellar in HOMEBREW_CELLARS:
        if cellar.is_dir():
            packages += sorted(path.relative_to(cellar).as_posix() for path in cellar.glob("*/*"))
    if sysroot := os.environ.get("SYSROOT"):
        package_list = Path(sysroot) / SYSROOT_PACKAGE_LIST
        if package_list.is_file():
            packages += package_list.read_text(encoding="utf-8").splitlines()
    return packages


def _digest(parts: list[str]) -> str:
    return hashlib.sha256("\n".join(parts).encode()).hexdigest()[:16]


def system_header_digest() -> str:
    """Hash what decides which system headers configure checks find, beyond the toolchain.

    Dependencies probe some headers unconditionally (SDL3's libudev.h, libarchive's sys/acl.h),
    so a package installed after the cache plan ran must not reuse results measured without it.
    Windows SDK and MSVC headers come from INCLUDE.
    """
    variables = [f"{name}={os.environ.get(name, '')}" for name in INCLUDE_PATH_VARIABLES]
    return _digest(variables + _package_inventory())


def planned_check_result_cache_args() -> list[str]:
    """Return the CMake arguments for the results cache that CI planned (``ci/cache/cache_plan.py``)."""
    directory = os.environ.get("QGC_CHECK_RESULT_CACHE_DIR")
    if not directory:
        return []
    salt = os.environ.get("QGC_CHECK_RESULT_CACHE_SALT", "")
    return [
        f"-DQGC_CHECK_RESULT_CACHE_DIR:PATH={directory}",
        f"-DQGC_CHECK_RESULT_CACHE_SALT:STRING={salt},system={system_header_digest()}",
    ]


def check_result_cache_args(source_dir: Path) -> list[str]:
    """Return the CMake arguments that let a developer's fresh configure reuse check results.

    CI plans its own cache (``ci/cache/cache_plan.py``). Empty on a Linux distribution whose
    packages cannot be listed: nothing would tell a result measured before an install from a
    current one.
    """
    if sys.platform.startswith("linux") and not _package_inventory():
        return []
    local = [
        f"{path} {path.stat().st_mtime_ns}"
        for directory in LOCAL_INSTALL_DIRS
        if directory.is_dir()
        for path in (directory, *sorted(directory.iterdir()))
        if path.exists()
    ]
    salt = (
        f"cpm={compute_cpm_fingerprint(source_dir)},system={system_header_digest()},"
        f"local={_digest(local)}"
    )
    return [
        f"-DQGC_CHECK_RESULT_CACHE_DIR:PATH={(source_dir / '.cache/configure-checks').as_posix()}",
        f"-DQGC_CHECK_RESULT_CACHE_SALT:STRING={salt}",
    ]
