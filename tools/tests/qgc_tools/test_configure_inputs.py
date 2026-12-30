"""The hashes that key caches of configure results."""

from __future__ import annotations

import json
import subprocess
from typing import TYPE_CHECKING

import pytest
from qgc_tools.configure_inputs import (
    INCLUDE_PATH_VARIABLES,
    PACKAGE_INVENTORIES,
    SYSROOT_PACKAGE_LIST,
    _configures_dependency,
    _grouped_check_files,
    check_result_cache_args,
    compute_check_fingerprint,
    compute_cpm_fingerprint,
    system_header_digest,
)

from .._helpers import REPO_ROOT

if TYPE_CHECKING:
    from pathlib import Path

pytestmark = pytest.mark.windows


def test_fingerprint_changes_when_dependency_file_changes(tmp_path):
    (tmp_path / "cmake/modules").mkdir(parents=True)
    (tmp_path / ".github").mkdir()
    (tmp_path / "CMakeLists.txt").write_text("project(QGC)\nCPMAddPackage(NAME foo)\n")
    (tmp_path / "cmake/modules/CPM.cmake").write_text("# helper\n")
    (tmp_path / ".github/build-config.json").write_text("{}\n")

    before = compute_cpm_fingerprint(tmp_path)
    (tmp_path / "CMakeLists.txt").write_text("project(QGC)\nCPMAddPackage(NAME bar)\n")
    after = compute_cpm_fingerprint(tmp_path)

    assert before != after


def test_fingerprint_includes_dependency_defaults_and_patches(tmp_path):
    (tmp_path / "cmake").mkdir()
    (tmp_path / "src").mkdir()
    options = tmp_path / "cmake/CustomOptions.cmake"
    options.write_text('set(QGC_MAVLINK_GIT_TAG "one")\n')
    before = compute_cpm_fingerprint(tmp_path)
    options.write_text('set(QGC_MAVLINK_GIT_TAG "two")\n')
    changed = compute_cpm_fingerprint(tmp_path)
    assert before != changed
    (tmp_path / "src/dependency.patch").write_text("a patch\n")
    patched = compute_cpm_fingerprint(tmp_path)
    assert changed != patched
    # The sparse checkout module declares no package but decides what a cached checkout holds.
    (tmp_path / "cmake/modules").mkdir()
    (tmp_path / "cmake/modules/GitSparseCheckout.cmake").write_text("function(checkout)\n")
    assert patched != compute_cpm_fingerprint(tmp_path)


def test_fingerprint_ignores_build_scripts_without_dependency_declarations(tmp_path):
    (tmp_path / "cmake").mkdir()
    (tmp_path / "src/Lib").mkdir(parents=True)
    helpers = tmp_path / "cmake/Helpers.cmake"
    sources = tmp_path / "src/CMakeLists.txt"
    declaring = tmp_path / "src/Lib/Lib.cmake"
    helpers.write_text("# Call after CPMAddPackage() with the target name\n")
    sources.write_text("target_sources(QGC PRIVATE a.cc)\n")
    declaring.write_text("CPMAddPackage(NAME lib VERSION 1)\n")
    before = compute_cpm_fingerprint(tmp_path)

    helpers.write_text("# Call after CPMAddPackage() with the library target name\n")
    sources.write_text("target_sources(QGC PRIVATE a.cc b.cc)\n")
    assert compute_cpm_fingerprint(tmp_path) == before

    declaring.write_text("CPMAddPackage(NAME lib VERSION 2)\n")
    assert compute_cpm_fingerprint(tmp_path) != before


def test_check_fingerprint_follows_only_what_decides_check_results(tmp_path, monkeypatch):
    _FakeInventory(monkeypatch, "pacman", "libusb 1\n")
    (tmp_path / ".github").mkdir()
    (tmp_path / "cmake").mkdir()
    (tmp_path / "src").mkdir()
    config = tmp_path / ".github/build-config.json"
    archive = tmp_path / "src/Archive.cmake"
    params = tmp_path / "src/Params.cmake"
    options = tmp_path / "cmake/CustomOptions.cmake"
    pins = {
        "qt": {"version": "6.12.0"},
        "gstreamer": {"version": {"sdk": "1.28.9"}},
        "android": {"ndk_full_version": "27.2"},
        "tools": {"ccache": "1"},
    }

    def fingerprint(changed_pins: dict | None = None) -> list[str]:
        config.write_text(json.dumps(pins | (changed_pins or {})))
        return check_result_cache_args(tmp_path)

    archive.write_text("CPMAddPackage(NAME archive VERSION 1)\n")
    params.write_text("CPMAddPackage(NAME params VERSION 1 DOWNLOAD_ONLY YES)\n")
    options.write_text("option(QGC_FEATURE OFF)\n")
    (tmp_path / "CMakeLists.txt").write_text("project(QGC)\n")
    before = fingerprint()
    shared = compute_check_fingerprint(tmp_path)

    params.write_text("CPMAddPackage(NAME params VERSION 2 DOWNLOAD_ONLY YES)\n")
    options.write_text("option(QGC_FEATURE ON)\n")
    (tmp_path / "CMakeLists.txt").write_text("project(QGroundControl)\n")
    assert fingerprint({"tools": {"ccache": "2"}}) == before

    for changed in (
        {"qt": {"version": "6.12.1"}},
        {"gstreamer": {"version": {"sdk": "1.30.0"}}},
        {"android": {"ndk_full_version": "28.0"}},
    ):
        assert fingerprint(changed) != before
    archive.write_text("CPMAddPackage(NAME archive VERSION 2)\n")
    updated = fingerprint()
    assert updated != before
    (tmp_path / "src/archive.patch").write_text("a patch\n")
    assert fingerprint() != updated
    assert compute_check_fingerprint(tmp_path) == shared


def test_the_files_of_a_check_group_leave_the_other_checks_alone(tmp_path, monkeypatch) -> None:
    """CMake hashes them for their own group, so a changed SDL3 option must not discard the rest."""
    _FakeInventory(monkeypatch, "pacman", "libusb 1\n")
    (tmp_path / "src").mkdir()
    caller = tmp_path / "src/CMakeLists.txt"
    included = tmp_path / "src/Archive.cmake"
    other = tmp_path / "src/Other.cmake"
    calling = (
        'qgc_begin_check_group(\n  Archive\n  FILES "${CMAKE_CURRENT_LIST_DIR}/Archive.cmake"'
        ' "${CMAKE_CURRENT_LIST_FILE}"\n  OPTIONS "^A(B)"\n)\nCPMAddPackage(NAME sdl VERSION 1)\n'
    )
    caller.write_text(calling)
    included.write_text("CPMAddPackage(NAME archive VERSION 1)\n")
    other.write_text("CPMAddPackage(NAME other VERSION 1)\n")
    before = check_result_cache_args(tmp_path)

    caller.write_text(calling.replace("VERSION 1", "VERSION 2"))
    included.write_text("CPMAddPackage(NAME archive VERSION 2)\n")
    assert check_result_cache_args(tmp_path) == before
    other.write_text("CPMAddPackage(NAME other VERSION 2)\n")
    assert check_result_cache_args(tmp_path) != before


def test_every_check_group_names_files_that_exist() -> None:
    source = REPO_ROOT / "src"
    calls = [
        path
        for path in source.rglob("CMakeLists.txt")
        if "qgc_begin_check_group(" in path.read_text(encoding="utf-8")
    ]
    assert calls
    for path in calls:
        grouped = _grouped_check_files([path])
        assert grouped, f"{path}: the files of its check group were not read"
        assert all(name.is_file() for name in grouped), path


def test_root_build_script_declares_no_dependency() -> None:
    """It changes often, and every change would discard the configure-check results."""
    assert not _configures_dependency(REPO_ROOT / "CMakeLists.txt")


class _FakeInventory:
    """Stands in for the package manager that system_header_digest queries."""

    def __init__(self, monkeypatch: pytest.MonkeyPatch, tool: str | None, stdout: str = "") -> None:
        self.stdout = stdout
        self.commands: list[tuple[str, ...]] = []
        monkeypatch.setattr(
            "qgc_tools.configure_inputs.shutil.which", lambda name: name if name == tool else None
        )
        monkeypatch.setattr("qgc_tools.configure_inputs.subprocess.run", self.run)
        monkeypatch.setattr("qgc_tools.configure_inputs.HOMEBREW_CELLARS", ())
        monkeypatch.setattr("qgc_tools.configure_inputs.LOCAL_INSTALL_DIRS", ())
        for name in INCLUDE_PATH_VARIABLES:
            monkeypatch.delenv(name, raising=False)

    def run(self, command, **_kwargs) -> subprocess.CompletedProcess[str]:
        self.commands.append(tuple(command))
        return subprocess.CompletedProcess(command, 0, self.stdout, "")


def test_system_header_digest_tracks_installed_packages(monkeypatch: pytest.MonkeyPatch) -> None:
    inventory = _FakeInventory(monkeypatch, "dpkg-query", "libc6-dev=2.39\nlibudev-dev=255\n")
    with_udev = system_header_digest()
    assert inventory.commands == [PACKAGE_INVENTORIES[0]]

    inventory.stdout = "libudev-dev=255\nlibc6-dev=2.39\n"
    assert system_header_digest() == with_udev, "package order must not matter"

    inventory.stdout = "libc6-dev=2.39\n"
    assert system_header_digest() != with_udev


def test_system_header_digest_tracks_include_paths_and_homebrew(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    _FakeInventory(monkeypatch, None)
    baseline = system_header_digest()

    monkeypatch.setenv(
        "INCLUDE", r"C:\Program Files (x86)\Windows Kits\10\include\10.0.26100.0\ucrt"
    )
    windows_sdk = system_header_digest()
    assert windows_sdk != baseline

    cellar = tmp_path / "Cellar"
    (cellar / "libusb/1.0.29").mkdir(parents=True)
    monkeypatch.setattr("qgc_tools.configure_inputs.HOMEBREW_CELLARS", (cellar,))
    assert system_header_digest() != windows_sdk


def test_system_header_digest_tracks_packages_unpacked_into_a_sysroot(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    _FakeInventory(monkeypatch, "dpkg-query", "libc6-dev=2.39\n")
    monkeypatch.setenv("SYSROOT", str(tmp_path))
    packages = tmp_path / SYSROOT_PACKAGE_LIST
    packages.write_text("libudev-dev_255_arm64.deb\n")
    before = system_header_digest()
    packages.write_text("libudev-dev_256_arm64.deb\n")
    assert system_header_digest() != before


def test_developer_check_results_follow_everything_that_can_change_them(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    source = tmp_path / "source"
    (source / "cmake").mkdir(parents=True)
    include = tmp_path / "include"
    include.mkdir()
    inventory = _FakeInventory(monkeypatch, "pacman", "libusb 1.0.29-1\n")
    monkeypatch.setattr("qgc_tools.configure_inputs.LOCAL_INSTALL_DIRS", (include,))

    seen = [check_result_cache_args(source)]
    assert (
        f"-DQGC_CHECK_RESULT_CACHE_DIR:PATH={source.as_posix()}/.cache/configure-checks" in seen[0]
    )
    assert check_result_cache_args(source) == seen[0]

    inventory.stdout += "systemd-libs 258-1\n"
    seen.append(check_result_cache_args(source))
    (include / "unpackaged.h").write_text("")
    seen.append(check_result_cache_args(source))
    (source / "cmake/Library.cmake").write_text("CPMAddPackage(NAME library VERSION 2)\n")
    seen.append(check_result_cache_args(source))
    assert len({tuple(args) for args in seen}) == len(seen)
    assert seen[-1][-1] == seen[-2][-1]


@pytest.mark.parametrize(("platform", "reuses"), [("linux", False), ("darwin", True)])
def test_check_results_are_not_reused_when_linux_packages_cannot_be_listed(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path, platform: str, reuses: bool
) -> None:
    _FakeInventory(monkeypatch, None)
    monkeypatch.setattr("qgc_tools.configure_inputs.sys.platform", platform)
    assert bool(check_result_cache_args(tmp_path)) is reuses
