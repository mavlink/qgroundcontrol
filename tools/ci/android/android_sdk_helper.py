#!/usr/bin/env python3
"""Install the pinned Android SDK and NDK into $ANDROID_SDK_ROOT with setup/install_android.py.
Exports their paths to later steps and runs the Gradle wrapper once; `debug-keystore` instead
creates the throwaway signing key for builds that have no release keystore.

android_sdk_helper.py                                   # install the SDK; needs JAVA_HOME
android_sdk_helper.py debug-keystore [--keystore PATH]  # throwaway signing key
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import append_github_env, append_github_path, gh_error
from common.platform import is_windows
from common.proc import MissingToolError, require_tools, run_with_retry
from setup.install_android import install_sdk

DEBUG_KEYSTORE_ALIAS = "androiddebugkey"
DEBUG_KEYSTORE_PASSWORD = "android"


def create_debug_keystore(keystore: Path) -> None:
    """Generate a throwaway signing key and point Qt's Android signing variables at it."""
    try:
        keytool = require_tools("keytool")["keytool"]
    except MissingToolError as error:
        gh_error(str(error))
        sys.exit(1)
    keystore_path = keystore.as_posix()
    subprocess.run(
        [
            keytool,
            "-genkey",
            "-v",
            "-keystore",
            keystore_path,
            "-storepass",
            DEBUG_KEYSTORE_PASSWORD,
            "-alias",
            DEBUG_KEYSTORE_ALIAS,
            "-keypass",
            DEBUG_KEYSTORE_PASSWORD,
            "-keyalg",
            "RSA",
            "-keysize",
            "2048",
            "-validity",
            "10000",
            "-dname",
            "CN=Android Debug,O=Android,C=US",
        ],
        check=True,
    )
    append_github_env(
        {
            "QT_ANDROID_KEYSTORE_PATH": keystore_path,
            "QT_ANDROID_KEYSTORE_ALIAS": DEBUG_KEYSTORE_ALIAS,
            "QT_ANDROID_KEYSTORE_STORE_PASS": DEBUG_KEYSTORE_PASSWORD,
            "QT_ANDROID_KEYSTORE_KEY_PASS": DEBUG_KEYSTORE_PASSWORD,
        }
    )


def _debug_keystore_main(argv: list[str]) -> None:
    parser = argparse.ArgumentParser(
        prog="android_sdk_helper.py debug-keystore",
        description="Create a debug keystore and export Qt's Android signing variables",
    )
    parser.add_argument(
        "--keystore", type=Path, help="Keystore to create (default: $RUNNER_TEMP/debug.keystore)"
    )
    args = parser.parse_args(argv)
    keystore = args.keystore
    if keystore is None:
        runner_temp = os.environ.get("RUNNER_TEMP")
        if not runner_temp:
            parser.error("--keystore is required when RUNNER_TEMP is unset")
        keystore = Path(runner_temp) / "debug.keystore"
    create_debug_keystore(keystore)


def main(argv: list[str] | None = None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["debug-keystore"]:
        _debug_keystore_main(argv[1:])
        return 0

    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--workspace", default=os.environ.get("GITHUB_WORKSPACE", "."))
    args = parser.parse_args(argv)
    missing = [name for name in ("ANDROID_SDK_ROOT", "JAVA_HOME") if not os.environ.get(name)]
    if missing:
        gh_error(f"{' and '.join(missing)} not set")
        return 1

    sdk = Path(os.environ["ANDROID_SDK_ROOT"])
    try:
        ndk = install_sdk(sdk, Path(os.environ["JAVA_HOME"]), accept_licenses=True)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        gh_error(f"Installing the Android SDK failed: {error}")
        return 1
    append_github_env(
        dict.fromkeys(("ANDROID_NDK_ROOT", "ANDROID_NDK_HOME", "ANDROID_NDK"), ndk.as_posix())
    )
    for directory in (sdk / "platform-tools", sdk / "cmdline-tools/latest/bin"):
        append_github_path(str(directory))

    gradlew = Path(args.workspace, "android", "gradlew.bat" if is_windows() else "gradlew")
    run_with_retry([str(gradlew), "--version"], timeout=300)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
