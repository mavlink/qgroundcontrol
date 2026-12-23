"""Tests for setup/install_android.py."""

from __future__ import annotations

import subprocess
from pathlib import Path
from unittest.mock import patch

import pytest
from common.build_config import load_build_config
from setup import install_android as mod

CONFIG = load_build_config()
JDK = CONFIG["tools"]["jdk"]


@pytest.fixture
def linux(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(mod, "is_macos", lambda: False)
    monkeypatch.setattr(mod, "is_linux", lambda: True)
    monkeypatch.setattr(mod, "host_arch", lambda: "x86_64")


def _fetch(calls: list[tuple[str, str]]):
    """Stand in for the verified download: create *member* in the staging directory."""

    def fetch(url: str, sha256: str, member: str, staging: Path) -> Path:
        calls.append((url, sha256))
        path = staging / member
        path.parent.mkdir(parents=True)
        path.write_text("")
        return path

    return fetch


def test_the_pinned_jdk_has_the_java_version_of_the_other_builds() -> None:
    major = CONFIG["android"]["java_version"]
    assert JDK["tag"].startswith(f"jdk-{major}.")
    assert JDK["repository"] == f"adoptium/temurin{major}-binaries"


def test_hosts_without_an_ndk_are_refused(linux, monkeypatch: pytest.MonkeyPatch) -> None:
    assert mod.host_platform() == "linux-x86_64"
    monkeypatch.setattr(mod, "host_arch", lambda: "aarch64")
    with pytest.raises(RuntimeError, match="no other NDK"):
        mod.host_platform()


@pytest.mark.parametrize("macos", [False, True])
def test_jdk_is_downloaded_once(linux, tmp_path, monkeypatch, macos: bool) -> None:
    monkeypatch.setattr(mod, "is_macos", lambda: macos)
    calls: list[tuple[str, str]] = []
    monkeypatch.setattr(mod, "fetch_release_member", _fetch(calls))

    homes = {mod.install_jdk(tmp_path) for _ in range(2)}

    assert homes == {tmp_path / JDK["tag"] / ("Contents/Home" if macos else ".")}
    platform = "darwin-x86_64" if macos else "linux-x86_64"
    asset = mod.jdk_asset(JDK["tag"], platform)
    assert [(url.rsplit("/", 1)[-1], digest) for url, digest in calls] == [
        (asset, JDK["sha256"][platform])
    ]


def test_command_line_tools_follow_the_pin(linux, tmp_path, monkeypatch) -> None:
    calls: list[tuple[str, str]] = []
    monkeypatch.setattr(mod, "fetch_release_member", _fetch(calls))
    (sdkmanager,) = {mod.install_command_line_tools(tmp_path) for _ in range(2)}
    assert sdkmanager.stat().st_mode & 0o111
    assert [digest for _, digest in calls] == [CONFIG["android"]["cmdline_tools_sha256"]["linux"]]

    (tmp_path / "cmdline-tools/latest/.qgc-version").write_text("older")
    mod.install_command_line_tools(tmp_path)
    assert len(calls) == 2


@pytest.mark.parametrize("accept", [False, True])
def test_licenses_are_accepted_unseen_only_on_request(tmp_path, accept: bool) -> None:
    def accept_license(command: list[str], **kwargs) -> subprocess.CompletedProcess[str]:
        assert (kwargs["input"] or "").startswith("y\n") is accept
        if accept:
            (tmp_path / "licenses").mkdir()
            (tmp_path / "licenses/android-sdk-license").write_text("")
        return subprocess.CompletedProcess(command, 0)

    with (
        patch.object(mod, "install_command_line_tools", return_value=Path("sdkmanager")),
        patch.object(mod.subprocess, "run", side_effect=accept_license),
        patch.object(mod, "run_with_retry") as install,
    ):
        if accept:
            mod.install_sdk(tmp_path, Path("/jdk"), accept)
            assert f"ndk;{CONFIG['android']['ndk_full_version']}" in install.call_args.args[0]
        else:
            with pytest.raises(RuntimeError, match="was not accepted"):
                mod.install_sdk(tmp_path, Path("/jdk"), accept)
            install.assert_not_called()


@pytest.mark.parametrize("present", [False, True])
def test_qt_kit_goes_beside_the_desktop_qt(tmp_path, present: bool) -> None:
    version = CONFIG["qt"]["version"]
    kit = tmp_path / version / "android_armv7"
    if present:
        (kit / "lib/cmake/Qt6").mkdir(parents=True)
        (kit / "lib/cmake/Qt6/qt.toolchain.cmake").write_text("")
    with (
        patch.object(mod, "find_qt_tool", return_value=tmp_path / version / "gcc_64/bin/qt-cmake"),
        patch.object(mod, "install_qt") as install,
    ):
        assert mod.install_qt_kit("armeabi-v7a", None) == {
            "QT_HOST_PATH": str(tmp_path / version / "gcc_64"),
            "QT_TARGET_ROOT_DIR": str(kit),
        }
    assert install.called is not present
    if not present:
        assert install.call_args.args[3:5] == ("android_armv7", tmp_path)


def test_environment_script_survives_a_path_with_spaces() -> None:
    script = mod.environment_script(Path("/my sdk"), Path("/my jdk"), {"QT_HOST_PATH": "/my qt"})
    result = subprocess.run(
        ["sh", "-c", f'{script}printf "%s\\n" "$ANDROID_NDK" "$QT_HOST_PATH" "$PATH"'],
        env={"PATH": "/usr/bin:/bin"},
        capture_output=True,
        text=True,
        check=True,
    )
    assert result.stdout.splitlines() == [
        f"/my sdk/ndk/{CONFIG['android']['ndk_full_version']}",
        "/my qt",
        "/my jdk/bin:/my sdk/cmdline-tools/latest/bin:/my sdk/platform-tools:/usr/bin:/bin",
    ]
