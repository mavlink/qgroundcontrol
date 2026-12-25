"""Tests for android_sdk_helper.py."""

from __future__ import annotations

import shutil
import subprocess
from typing import TYPE_CHECKING, Any

import pytest
from ci.android import android_sdk_helper as mod

from ..._helpers import REPO_ROOT, get_steps, load_action, load_workflow

if TYPE_CHECKING:
    from pathlib import Path


@pytest.mark.parametrize("missing", ["ANDROID_SDK_ROOT", "JAVA_HOME"])
def test_missing_environment_fails(monkeypatch, capsys, missing: str) -> None:
    monkeypatch.setenv("ANDROID_SDK_ROOT", "/sdk")
    monkeypatch.setenv("JAVA_HOME", "/jdk")
    monkeypatch.delenv(missing)
    assert mod.main([]) == 1
    assert f"{missing} not set" in capsys.readouterr().out


@pytest.mark.parametrize("windows", [False, True])
def test_installs_the_sdk_and_exports_its_paths(
    monkeypatch, tmp_path: Path, gh_env: Path, windows: bool
) -> None:
    sdk, path_file = tmp_path / "sdk", tmp_path / "path"
    monkeypatch.setenv("ANDROID_SDK_ROOT", str(sdk))
    monkeypatch.setenv("JAVA_HOME", str(tmp_path / "jdk"))
    monkeypatch.setenv("GITHUB_PATH", str(path_file))
    monkeypatch.setattr(mod, "is_windows", lambda: windows)
    installs: list[tuple[Any, ...]] = []
    monkeypatch.setattr(
        mod,
        "install_sdk",
        lambda *args, **kwargs: installs.append((*args, kwargs)) or sdk / "ndk/27.2.1",
    )
    gradle: list[tuple[list[str], dict[str, Any]]] = []
    monkeypatch.setattr(mod, "run_with_retry", lambda cmd, **kw: gradle.append((cmd, kw)))

    assert mod.main(["--workspace", str(tmp_path)]) == 0

    assert installs == [(sdk, tmp_path / "jdk", {"accept_licenses": True})]
    ndk = (sdk / "ndk/27.2.1").as_posix()
    assert gh_env.read_text().splitlines() == [
        f"{name}={ndk}" for name in ("ANDROID_NDK_ROOT", "ANDROID_NDK_HOME", "ANDROID_NDK")
    ]
    assert path_file.read_text().splitlines() == [
        str(sdk / "platform-tools"),
        str(sdk / "cmdline-tools/latest/bin"),
    ]
    wrapper = "gradlew.bat" if windows else "gradlew"
    assert gradle == [([str(tmp_path / "android" / wrapper), "--version"], {"timeout": 300})]


def test_a_failed_install_is_reported(monkeypatch, capsys) -> None:
    monkeypatch.setenv("ANDROID_SDK_ROOT", "/sdk")
    monkeypatch.setenv("JAVA_HOME", "/jdk")

    def fail(*_args: Any, **_kwargs: Any) -> None:
        raise subprocess.CalledProcessError(1, ["sdkmanager"])

    monkeypatch.setattr(mod, "install_sdk", fail)
    assert mod.main([]) == 1
    assert "Installing the Android SDK failed" in capsys.readouterr().out


def test_build_setup_targets_first_installed_android_abi() -> None:
    action = load_action("build-setup")
    installs = [
        step for step in action["runs"]["steps"] if step.get("id", "").startswith("qt-android-")
    ]

    # android_matrix.py emits only these ABIs; the first installed one supplies the target root.
    assert [step["with"]["arch"] for step in installs] == [
        "android_arm64_v8a",
        "android_armv7",
        "android_x86_64",
    ]
    roots = ["qt-ios", *(step["id"] for step in installs)]
    assert " ".join(action["outputs"]["target_qt_root_dir"]["value"].split()) == (
        "${{ " + " || ".join(f"steps.{root}.outputs.qt_root_dir" for root in roots) + " }}"
    )
    # build_setup.py sets these flags only in android mode (test_build_setup.py).
    for step, flag in zip(installs, ("arm64", "armv7", "x86_64"), strict=True):
        assert step["if"] == f"steps.plan.outputs.android_{flag} == 'true'"
        assert step["with"]["export-env"] == "false"


def test_debug_keystore_signs_with_throwaway_key_and_exports_qt_env(
    monkeypatch, tmp_path: Path, gh_env: Path
) -> None:
    monkeypatch.setenv("RUNNER_TEMP", str(tmp_path))
    monkeypatch.setattr(shutil, "which", lambda name: f"/jdk/bin/{name}")
    calls: list[list[str]] = []
    monkeypatch.setattr(
        subprocess,
        "run",
        lambda cmd, **kw: calls.append(list(cmd)) or subprocess.CompletedProcess(cmd, 0),
    )

    mod.main(["debug-keystore"])

    keystore = (tmp_path / "debug.keystore").as_posix()
    (keytool,) = calls
    assert keytool[:4] == ["/jdk/bin/keytool", "-genkey", "-v", "-keystore"]
    assert keytool[4] == keystore
    options = dict(zip(keytool[5::2], keytool[6::2], strict=True))
    assert options == {
        "-storepass": "android",
        "-alias": "androiddebugkey",
        "-keypass": "android",
        "-keyalg": "RSA",
        "-keysize": "2048",
        "-validity": "10000",
        "-dname": "CN=Android Debug,O=Android,C=US",
    }
    assert gh_env.read_text().splitlines() == [
        f"QT_ANDROID_KEYSTORE_PATH={keystore}",
        "QT_ANDROID_KEYSTORE_ALIAS=androiddebugkey",
        "QT_ANDROID_KEYSTORE_STORE_PASS=android",
        "QT_ANDROID_KEYSTORE_KEY_PASS=android",
    ]


def test_debug_keystore_requires_a_location_and_keytool(
    monkeypatch, tmp_path: Path, capsys
) -> None:
    with pytest.raises(SystemExit) as exc:
        mod.main(["debug-keystore"])
    assert exc.value.code == 2

    monkeypatch.setattr(shutil, "which", lambda _name: None)
    with pytest.raises(SystemExit) as exc:
        mod.main(["debug-keystore", "--keystore", str(tmp_path / "debug.keystore")])
    assert exc.value.code == 1
    assert "keytool not found" in capsys.readouterr().out


def test_pull_request_legs_sign_with_a_debug_keystore() -> None:
    assert "ANDROID_SDK_ROOT" not in str(load_action("build-setup")["runs"]["steps"])
    assert "ANDROID_SDK_ROOT" not in (REPO_ROOT / ".github/workflows/android.yml").read_text()
    steps = {step["name"]: step for step in get_steps(load_workflow("android.yml"), "build")}
    # The release keystore password resolves empty on pull requests, so every PR leg signs with it.
    assert steps["Create Debug Keystore"]["if"] == (
        "${{ env.QT_ANDROID_KEYSTORE_STORE_PASS == '' || !matrix.primary }}"
    )
