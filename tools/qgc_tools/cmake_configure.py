"""CMake configure-preset selection and ``qt-cmake`` invocation.

Shared by the ``tools/configure.py`` developer CLI and CI's ``cmake_helper.py configure``.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

from common.build_config import get_build_config_value
from common.cmake import read_cache_var
from common.git import run_git
from common.proc import run_captured, run_tee
from common.qt import find_qt_tool

__all__ = [
    "LOCAL_PRESETS",
    "CMakeConfig",
    "configure",
    "find_qt_cmake",
    "local_cache_args",
    "local_compiler_args",
    "select_preset",
]

LOCAL_PRESETS = {
    "Debug": "default",
    "Release": "default-release",
    "RelWithDebInfo": "default-relwithdebinfo",
    "MinSizeRel": "default-minsizerel",
}


@dataclass
class CMakeConfig:
    """CMake invocation options."""

    source_dir: Path = field(default_factory=lambda: Path("."))
    # None keeps the preset's binaryDir, so `cmake --build --preset` finds the tree.
    build_dir: Path | None = None
    build_type: str = "Debug"
    testing: bool = False
    preset: str | None = None
    stable: bool = False
    use_qt_cmake: bool = True
    qt_root: Path | None = None
    extra_args: list[str] = field(default_factory=list)


def select_preset(config: CMakeConfig) -> str:
    """Return the explicit preset, or the canonical local preset for the build type."""
    return config.preset or LOCAL_PRESETS[config.build_type]


def _build_dir(config: CMakeConfig) -> Path:
    """Return the build directory: the explicit one, or the ``binaryDir`` of QGC's presets."""
    preset = select_preset(config)
    default = config.source_dir / "build"
    return config.build_dir or (default if preset == "default" else default / preset)


def _last_cmake(config: CMakeConfig) -> str | None:
    """Return the CMake that last configured the build directory, if it is still installed.

    CMake writes its own path into the build commands, so another one would run most of them again.
    """
    if "--fresh" in config.extra_args:
        return None
    cmake = read_cache_var(_build_dir(config) / "CMakeCache.txt", "_QGC_CMAKE_COMMAND")
    return cmake if cmake and Path(cmake).is_file() else None


def local_cache_args(config: CMakeConfig) -> list[str]:
    """Share downloads and compiler storage with the main checkout for new local worktrees."""
    if (
        os.environ.get("CI")
        or not (config.source_dir / ".git").is_file()
        or (_build_dir(config) / "CMakeCache.txt").exists()
    ):
        return []
    result = run_git(
        "rev-parse", "--path-format=absolute", "--git-common-dir", cwd=config.source_dir
    )
    common = Path(result.stdout.strip())
    if result.returncode or not common.is_absolute() or common.name != ".git":
        return []
    cache = common.parent / ".cache"
    args = [f"-DQGC_CCACHE_DIR:PATH={cache.as_posix()}/ccache"]
    if not os.environ.get("CPM_SOURCE_CACHE"):
        args.append(f"-DCPM_SOURCE_CACHE:PATH={cache.as_posix()}/CPM")
    return args


def local_compiler_args(config: CMakeConfig) -> list[str]:
    """Choose Clang for a new local Debug build on Linux, where it builds much faster than GCC.

    An existing build directory keeps its compiler, and CC, CXX or a -D argument overrides the
    choice. The other presets keep the default compiler, as CI does.
    """
    if (
        sys.platform != "linux"
        or select_preset(config) != LOCAL_PRESETS["Debug"]
        or (_build_dir(config) / "CMakeCache.txt").exists()
        or os.environ.get("CC")
        or os.environ.get("CXX")
        or any(
            arg.startswith(("-DCMAKE_C_COMPILER", "-DCMAKE_CXX_COMPILER", "-DCMAKE_TOOLCHAIN_FILE"))
            for arg in config.extra_args
        )
        or not (shutil.which("clang") and shutil.which("clang++"))
    ):
        return []
    # Clang uses the C++ headers of the newest GCC, which may be too new for it, or not installed.
    probe = run_captured(
        ["clang++", "-std=c++20", "-fsyntax-only", "-x", "c++", "-"],
        input_text="#include <atomic>\n",
    )
    if probe.returncode != 0:
        print(
            "Compiler: the default one, because Clang cannot use the installed C++ standard library"
        )
        return []
    print("Compiler: Clang (set CC and CXX to choose another)")
    return ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]


def find_qt_cmake(qt_root: Path | None = None) -> Path | None:
    """Find ``qt-cmake`` in *qt_root*, ``$QT_ROOT_DIR``, or a standard Qt install.

    Among standard installs, the version build-config.json pins comes before the newest: configure
    rejects a Qt newer than the pinned one.
    """
    pinned = get_build_config_value("qt.version") or "*"
    return find_qt_tool("qt-cmake", version=pinned, qt_root=qt_root) or find_qt_tool(
        "qt-cmake", qt_root=qt_root
    )


def configure(config: CMakeConfig, *, log_file: Path | None = None) -> int:
    """Run CMake configuration and return its exit code.

    With *log_file*, CMake's combined output also goes to that file as it streams.
    """
    preset = select_preset(config)

    qt_cmake: Path | None = None
    if config.use_qt_cmake:
        qt_cmake = find_qt_cmake(config.qt_root)
        if not qt_cmake:
            print(
                "Error: qt-cmake not found. Run `just qt` to install the configured Qt into ~/Qt, "
                "or set QT_ROOT_DIR to a Qt kit directory (the one containing bin/qt-cmake).",
                file=sys.stderr,
            )
            return 1
    last_cmake = _last_cmake(config)
    cmake_cmd = last_cmake or str(qt_cmake or "cmake")
    print(f"Using: {cmake_cmd}")

    args = [cmake_cmd, "--preset", preset, "-S", str(config.source_dir)]
    if config.build_dir is not None:
        args += ["-B", str(config.build_dir)]
    if config.testing:
        args.append("-DQGC_BUILD_TESTING=ON")
    if config.stable:
        args.append("-DQGC_STABLE_BUILD=ON")
    args.extend(config.extra_args)

    build_dir = config.build_dir or "the preset's binaryDir"
    print(f"Preset: {preset}")
    print(f"Build dir: {build_dir}")

    env = os.environ.copy()
    if qt_cmake:
        env["QT_ROOT_DIR"] = str(qt_cmake.parent.parent.resolve())
        if last_cmake:
            # What qt-cmake does besides choosing a CMake
            env["CMAKE_TOOLCHAIN_FILE"] = str(
                qt_cmake.parent / "../lib/cmake/Qt6/qt.toolchain.cmake"
            )
    elif config.qt_root:
        env["QT_ROOT_DIR"] = str(config.qt_root.resolve())
    if log_file is None:
        returncode = subprocess.run(args, env=env, check=False).returncode
    else:
        log_file.parent.mkdir(parents=True, exist_ok=True)
        # Windows runs qt-cmake.bat, whose arguments a Bash pipeline would re-quote.
        returncode = run_tee(args, log_file, env=env, bash_pipeline=False)
    if returncode != 0:
        return returncode

    print(f"Configured: {build_dir}")
    return 0
