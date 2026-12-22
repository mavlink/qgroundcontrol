"""Tests for tools/setup/qt_installer/repo.py: repository layout and package selection.

The fixtures are Qt 6.12.0 Updates.xml files from download.qt.io, trimmed to the base packages and
a few addons (qtlocation, qtquick3d, qtshadertools, qthttpserver, qtwebsockets, qtserialport).
"""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from setup.qt_installer import repo
from setup.qt_installer.repo import (
    QtRequest,
    effective_host,
    host_desktop_arch,
    is_cross_arch,
    resolve_plan,
)

from .._helpers import TOOLS_DIR

if TYPE_CHECKING:
    from syrupy.assertion import SnapshotAssertion

pytestmark = pytest.mark.windows

FIXTURES = TOOLS_DIR / "tests" / "fixtures" / "qt_installer"
MODULES = (
    "qtlocation",
    "qtquick3d",
    "qtshadertools",
    "qthttpserver",
    "qtwebsockets",
    "qtserialport",
)
IOS_MODULES = tuple(module for module in MODULES if module != "qtserialport")
ROOT = "online/qtsdkrepository"

# Every combination CI installs: (host, target, arch) -> (Updates.xml directory, arch directory).
COMBINATIONS = {
    ("linux", "desktop", "linux_gcc_64"): ("linux_x64/desktop/qt6_6120/qt6_6120", "gcc_64"),
    ("linux_arm64", "desktop", "linux_gcc_arm64"): (
        "linux_arm64/desktop/qt6_6120/qt6_6120",
        "gcc_arm64",
    ),
    ("mac", "desktop", "clang_64"): ("mac_x64/desktop/qt6_6120/qt6_6120", "macos"),
    ("mac", "ios", "ios_device"): ("mac_x64/ios/qt6_6120/qt6_6120_device", "ios_device"),
    ("mac", "ios", "ios_simulator_x86_64"): (
        "mac_x64/ios/qt6_6120/qt6_6120_simulator_x86_64",
        "ios_simulator_x86_64",
    ),
    ("mac", "ios", "ios_simulator_arm64"): (
        "mac_x64/ios/qt6_6120/qt6_6120_simulator_arm64",
        "ios_simulator_arm64",
    ),
    ("windows", "desktop", "win64_msvc2022_64"): (
        "windows_x86/desktop/qt6_6120/qt6_6120_msvc2022_64",
        "msvc2022_64",
    ),
    ("windows", "desktop", "win64_msvc2022_arm64_cross_compiled"): (
        "windows_x86/desktop/qt6_6120/qt6_6120_msvc2022_arm64_cross_compiled",
        "msvc2022_arm64",
    ),
    ("windows_arm64", "desktop", "win64_msvc2022_arm64"): (
        "windows_arm64/desktop/qt6_6120/qt6_6120",
        "msvc2022_arm64",
    ),
    ("linux", "android", "android_arm64_v8a"): (
        "all_os/android/qt6_6120/qt6_6120_arm64_v8a",
        "android_arm64_v8a",
    ),
    ("mac", "android", "android_arm64_v8a"): (
        "all_os/android/qt6_6120/qt6_6120_arm64_v8a",
        "android_arm64_v8a",
    ),
    ("windows", "android", "android_arm64_v8a"): (
        "all_os/android/qt6_6120/qt6_6120_arm64_v8a",
        "android_arm64_v8a",
    ),
    ("all_os", "android", "android_arm64_v8a"): (
        "all_os/android/qt6_6120/qt6_6120_arm64_v8a",
        "android_arm64_v8a",
    ),
    ("linux", "android", "android_armv7"): (
        "all_os/android/qt6_6120/qt6_6120_armv7",
        "android_armv7",
    ),
    ("linux", "android", "android_x86_64"): (
        "all_os/android/qt6_6120/qt6_6120_x86_64",
        "android_x86_64",
    ),
}
# One fixture per repository directory; Android's other hosts share the linux entries' fixtures.
FIXTURE_COMBINATIONS = [
    key
    for key in COMBINATIONS
    if key[0] != "all_os"
    and not (key[1] == "android" and key[0] != "linux")
    and key[2] != "ios_simulator_arm64"
]


def _request(host: str, target: str, arch: str, **kwargs) -> QtRequest:
    return QtRequest(host, target, "6.12.0", arch, **kwargs)


def _updates(request: QtRequest) -> bytes:
    name = request.repo_dir.removeprefix(f"{ROOT}/").replace("/", "_")
    return (FIXTURES / f"{name}.Updates.xml").read_bytes()


def _modules(target: str) -> tuple[str, ...]:
    return IOS_MODULES if target == "ios" else MODULES


@pytest.mark.parametrize(
    ("host", "target", "arch", "version", "directory"),
    [
        # The Windows x64 desktop repository split per arch in 6.11, iOS per SDK in 6.12.
        (
            "windows",
            "desktop",
            "win64_msvc2022_64",
            "6.10.2",
            "windows_x86/desktop/qt6_6102/qt6_6102",
        ),
        (
            "windows",
            "desktop",
            "win64_msvc2022_64",
            "6.11.0",
            "windows_x86/desktop/qt6_6110/qt6_6110_msvc2022_64",
        ),
        ("mac", "ios", "ios", "6.11.0", "mac_x64/ios/qt6_6110/qt6_6110"),
        ("linux", "android", "android_x86_64", "6.8.3", "all_os/android/qt6_683/qt6_683_x86_64"),
    ],
)
def test_repository_splits_follow_the_qt_version(host, target, arch, version, directory) -> None:
    assert QtRequest(host, target, version, arch).repo_dir == f"{ROOT}/{directory}"


@pytest.mark.parametrize("version", ["6.7.3", "6.12", "6.12.0-beta1", "latest"])
def test_rejects_unsupported_versions(version: str) -> None:
    with pytest.raises(ValueError, match=r"Qt 6\.8\+"):
        QtRequest("linux", "desktop", version, "linux_gcc_64")


def test_rejects_unknown_desktop_hosts() -> None:
    with pytest.raises(ValueError, match="Unknown Qt host"):
        _request("all_os", "desktop", "linux_gcc_64")
    with pytest.raises(ValueError, match="No desktop Qt"):
        host_desktop_arch("solaris", "android_armv7")


@pytest.mark.parametrize(
    ("platform", "expected"), [("linux", "linux"), ("darwin", "mac"), ("win32", "windows")]
)
def test_all_os_resolves_to_the_running_platform(monkeypatch, platform: str, expected: str) -> None:
    monkeypatch.setattr(repo.sys, "platform", platform)
    assert effective_host("all_os") == expected
    assert effective_host("linux_arm64") == "linux_arm64"


def test_cross_arches() -> None:
    assert is_cross_arch("android", "android_armv7")
    assert is_cross_arch("ios", "ios_device")
    assert is_cross_arch("desktop", "win64_msvc2022_arm64_cross_compiled")
    assert not is_cross_arch("desktop", "win64_msvc2022_arm64")


@pytest.mark.parametrize(("host", "target", "arch"), FIXTURE_COMBINATIONS)
def test_resolved_archives(host, target, arch, snapshot: SnapshotAssertion) -> None:
    """Review archive-list changes in the .ambr diff; refresh with --snapshot-update."""
    request = _request(host, target, arch, modules=_modules(target))
    plan = resolve_plan(request, _updates(request))

    prefix = f"{request.repo_dir}/"
    assert all(archive.url_path.startswith(prefix) for archive in plan.archives)
    assert not any("debug" in archive.filename for archive in plan.archives)
    assert plan.unlisted_dependencies == (("qtquick3d", "qtquicktimeline"),)
    assert [f"{a.dest} <- {a.package}/{a.filename}" for a in plan.archives] == snapshot


def test_unknown_modules_fail() -> None:
    request = _request("mac", "ios", "ios_device", modules=("qtlocation", "qtserialport", "qtnope"))
    with pytest.raises(LookupError, match="has no modules qtserialport qtnope"):
        resolve_plan(request, _updates(request))


def test_missing_base_package_fails() -> None:
    request = _request("linux", "desktop", "linux_gcc_64")
    with pytest.raises(LookupError, match="No linux_gcc_64 base package"):
        resolve_plan(
            request, b"<Updates><PackageUpdate><Name>other</Name></PackageUpdate></Updates>"
        )


@pytest.mark.parametrize(
    "target_dir", ["@TargetDir@/6.12.0/msvc2022_64", "@TargetDir@/6.12.0/gcc_64/../../..", ""]
)
def test_archives_extracting_outside_the_arch_directory_fail(target_dir: str) -> None:
    operation = (
        f'<Operations><Operation name="Extract"><Argument>{target_dir}</Argument>'
        "<Argument>qtbase.7z</Argument></Operation></Operations>"
        if target_dir
        else ""
    )
    xml = (
        "<Updates><PackageUpdate><Name>qt.qt6.6120.linux_gcc_64</Name><Version>6.12.0-0-1</Version>"
        f"<DownloadableArchives>qtbase.7z</DownloadableArchives>{operation}</PackageUpdate></Updates>"
    )
    with pytest.raises(LookupError, match=r"outside 6\.12\.0/gcc_64"):
        resolve_plan(_request("linux", "desktop", "linux_gcc_64"), xml.encode())
