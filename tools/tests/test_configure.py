"""Preset-selection, qt-cmake invocation, and CLI contracts for the configure tool."""

from __future__ import annotations

import subprocess
from pathlib import Path
from typing import Any

import configure as configure_cli
import pytest
from qgc_tools.cmake_configure import (
    CMakeConfig,
    configure,
    local_cache_args,
    local_compiler_args,
    select_preset,
)

from ._helpers import commit_files, git

pytestmark = pytest.mark.windows

MODULE = "qgc_tools.cmake_configure"


def _capture_run(monkeypatch: pytest.MonkeyPatch, invocation: dict[str, Any]) -> None:
    def fake_run(args: list[str], **kwargs: Any) -> subprocess.CompletedProcess[list[str]]:
        invocation.update(args=args, **kwargs)
        return subprocess.CompletedProcess(args, 0)

    monkeypatch.setattr(f"{MODULE}.subprocess.run", fake_run)


def test_select_preset_maps_build_types_and_honors_explicit_preset() -> None:
    expected = {
        "Debug": "default",
        "Release": "default-release",
        "RelWithDebInfo": "default-relwithdebinfo",
        "MinSizeRel": "default-minsizerel",
    }
    for build_type, preset in expected.items():
        assert select_preset(CMakeConfig(build_type=build_type)) == preset
    assert select_preset(CMakeConfig(build_type="Release", preset="Linux-deb")) == "Linux-deb"


def test_configure_uses_preset_and_exports_qt_root(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    qt_root = tmp_path / "qt"
    qt_cmake = qt_root / "bin" / "qt-cmake"
    qt_cmake.parent.mkdir(parents=True)
    qt_cmake.touch(mode=0o755)
    invocation: dict[str, Any] = {}

    _capture_run(monkeypatch, invocation)
    assert (
        configure(
            CMakeConfig(
                source_dir=tmp_path,
                build_dir=tmp_path / "build",
                build_type="Release",
                qt_root=qt_root,
            )
        )
        == 0
    )

    args = invocation["args"]
    assert args[:3] == [str(qt_cmake), "--preset", "default-release"]
    assert args[args.index("-B") + 1] == str(tmp_path / "build")
    assert "-G" not in args
    assert not any(str(arg).startswith("-DCMAKE_BUILD_TYPE=") for arg in args)
    assert not any(str(arg).startswith("-DQGC_BUILD_TESTING=") for arg in args)
    assert invocation["env"]["QT_ROOT_DIR"] == str(qt_root.resolve())


def test_configure_without_build_dir_keeps_the_preset_binary_dir(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    # An explicit -B would move non-default presets out of build/<preset>, where
    # `cmake --build --preset` and `ctest --preset` look for the tree.
    invocation: dict[str, Any] = {}

    _capture_run(monkeypatch, invocation)
    assert (
        configure(
            CMakeConfig(source_dir=tmp_path, preset="Linux-debug", testing=True, use_qt_cmake=False)
        )
        == 0
    )

    assert invocation["args"] == [
        "cmake",
        "--preset",
        "Linux-debug",
        "-S",
        str(tmp_path),
        "-DQGC_BUILD_TESTING=ON",
    ]


@pytest.mark.parametrize(
    ("preset", "folder", "extra_args", "installed", "kept"),
    [
        ("default", "build", [], True, True),
        ("Linux-debug", "build/Linux-debug", [], True, True),
        ("default", "build", ["--fresh"], True, False),
        ("default", "build", [], False, False),
    ],
)
def test_configure_keeps_the_cmake_of_the_build_directory(
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
    preset: str,
    folder: str,
    extra_args: list[str],
    installed: bool,
    kept: bool,
) -> None:
    qt_cmake = tmp_path / "qt/bin/qt-cmake"
    qt_cmake.parent.mkdir(parents=True)
    qt_cmake.touch(mode=0o755)
    last_cmake = tmp_path / "other/cmake"
    if installed:
        last_cmake.parent.mkdir()
        last_cmake.touch()
    cache = tmp_path / folder / "CMakeCache.txt"
    cache.parent.mkdir(parents=True)
    cache.write_text(f"_QGC_CMAKE_COMMAND:INTERNAL={last_cmake.as_posix()}\n")
    monkeypatch.delenv("CMAKE_TOOLCHAIN_FILE", raising=False)
    invocation: dict[str, Any] = {}
    _capture_run(monkeypatch, invocation)

    config = CMakeConfig(
        source_dir=tmp_path, preset=preset, qt_root=tmp_path / "qt", extra_args=extra_args
    )
    assert configure(config) == 0

    assert Path(invocation["args"][0]) == (last_cmake if kept else qt_cmake)
    # qt-cmake passes the toolchain itself.
    assert ("CMAKE_TOOLCHAIN_FILE" in invocation["env"]) == kept


def test_only_new_local_worktrees_share_caches(
    git_repo: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.delenv("CI", raising=False)
    monkeypatch.delenv("CPM_SOURCE_CACHE", raising=False)
    main = git_repo.resolve()
    commit_files(main, {"file": "test"}, "base")
    tree = main / "second"
    git(main, "worktree", "add", "--detach", str(tree))
    config = CMakeConfig(source_dir=tree)
    shared = f"-DQGC_CCACHE_DIR:PATH={main.as_posix()}/.cache/ccache"
    assert local_cache_args(CMakeConfig(source_dir=main)) == []
    assert local_cache_args(config) == [
        shared,
        f"-DCPM_SOURCE_CACHE:PATH={main.as_posix()}/.cache/CPM",
    ]
    monkeypatch.setenv("CPM_SOURCE_CACHE", "custom")
    assert local_cache_args(config) == [shared]
    monkeypatch.setenv("CI", "1")
    assert local_cache_args(config) == []
    monkeypatch.delenv("CI")
    (tree / "build").mkdir()
    (tree / "build/CMakeCache.txt").touch()
    assert local_cache_args(config) == []


CLANG_ARGS = ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]


@pytest.mark.parametrize(
    ("change", "expected"),
    [
        ({}, CLANG_ARGS),
        ({"preset": "default"}, CLANG_ARGS),
        ({"platform": "darwin"}, []),
        ({"build_type": "Release"}, []),
        ({"preset": "Linux-debug"}, []),
        ({"env": "CC"}, []),
        ({"env": "CXX"}, []),
        ({"extra_args": ["-DCMAKE_CXX_COMPILER=g++"]}, []),
        ({"extra_args": ["-DCMAKE_TOOLCHAIN_FILE=cross.cmake"]}, []),
        ({"installed": ("clang",)}, []),
        ({"probe": 1}, []),
        ({"configured": True}, []),
    ],
    ids=str,
)
def test_a_new_debug_build_uses_clang(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch, change: dict[str, Any], expected: list[str]
) -> None:
    installed = change.get("installed", ("clang", "clang++"))
    monkeypatch.setattr(f"{MODULE}.sys.platform", change.get("platform", "linux"))
    monkeypatch.setattr(f"{MODULE}.shutil.which", lambda name: name if name in installed else None)
    monkeypatch.setattr(
        f"{MODULE}.run_captured",
        lambda args, **_kwargs: subprocess.CompletedProcess(args, change.get("probe", 0)),
    )
    for name in ("CC", "CXX"):
        monkeypatch.delenv(name, raising=False)
    if name := change.get("env"):
        monkeypatch.setenv(name, "gcc")
    if change.get("configured"):
        (tmp_path / "build").mkdir()
        (tmp_path / "build/CMakeCache.txt").touch()

    options = {key: change[key] for key in ("build_type", "preset", "extra_args") if key in change}
    assert local_compiler_args(CMakeConfig(source_dir=tmp_path, **options)) == expected


def test_configure_requires_qt_cmake_by_default(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]
) -> None:
    def unexpected_run(*_args: object, **_kwargs: object) -> None:
        raise AssertionError("cmake should not run when qt-cmake is unavailable")

    monkeypatch.setattr(f"{MODULE}.find_qt_cmake", lambda _root: None)
    monkeypatch.setattr(f"{MODULE}.subprocess.run", unexpected_run)

    assert configure(CMakeConfig(source_dir=tmp_path, build_dir=tmp_path / "build")) == 1
    # The error names the recipe that installs Qt where find_qt_cmake() looks; plain cmake
    # (--no-qt-cmake) would only fail later, at find_package(Qt6).
    error = capsys.readouterr().err
    assert "Run `just qt`" in error
    assert "QT_ROOT_DIR" in error
    assert "--no-qt-cmake" not in error


def test_configure_log_tees_through_a_python_pipe_into_a_new_build_dir(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    calls: list[tuple[list[str], Path, dict[str, Any]]] = []

    def fake_run_tee(args: list[str], output_file: Path, **kwargs: Any) -> int:
        assert output_file.parent.is_dir()
        calls.append((args, output_file, kwargs))
        return 2

    monkeypatch.setattr(f"{MODULE}.run_tee", fake_run_tee)
    monkeypatch.setattr(f"{MODULE}.subprocess.run", lambda *_a, **_k: pytest.fail("not teed"))
    log = tmp_path / "build" / "cmake-configure.log"
    config = CMakeConfig(source_dir=tmp_path, build_dir=tmp_path / "build", use_qt_cmake=False)

    assert configure(config, log_file=log) == 2
    ((args, output_file, kwargs),) = calls
    assert args[:3] == ["cmake", "--preset", "default"]
    assert output_file == log
    assert kwargs["bash_pipeline"] is False


def test_cli_rejects_raw_unity_flags() -> None:
    # Raw CMAKE_UNITY_BUILD also unity-builds third-party targets; QGC_UNITY_BUILD is the supported switch.
    for flag in ("--unity", "--unity-batch=8"):
        with pytest.raises(SystemExit):
            configure_cli.parse_args([flag])


def test_cli_forwards_options_and_extra_cmake_arguments(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    invocation: dict[str, Any] = {}
    _capture_run(monkeypatch, invocation)
    monkeypatch.setattr(
        configure_cli, "local_cache_args", lambda _config: ["-DQGC_CCACHE_DIR:PATH=shared"]
    )
    monkeypatch.setattr(
        configure_cli,
        "check_result_cache_args",
        lambda _source: ["-DQGC_CHECK_RESULT_CACHE_DIR:PATH=checks"],
    )
    assert (
        configure_cli.main(
            [
                "-B",
                str(tmp_path / "out"),
                "--release",
                "--no-qt-cmake",
                "--",
                "-DQGC_UNITY_BUILD=ON",
            ]
        )
        == 0
    )
    args = invocation["args"]
    assert args[:3] == ["cmake", "--preset", "default-release"]
    assert args[args.index("-S") + 1] == str(Path(configure_cli.__file__).resolve().parents[1])
    assert args[args.index("-B") + 1] == str(tmp_path / "out")
    assert args[-1] == "-DQGC_UNITY_BUILD=ON"
    assert "-DQGC_CCACHE_DIR:PATH=shared" in args[:-1]
    assert "-DQGC_CHECK_RESULT_CACHE_DIR:PATH=checks" in args[:-1]
    assert not any("CMAKE_UNITY_BUILD" in arg for arg in args)
