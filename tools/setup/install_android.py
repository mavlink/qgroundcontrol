#!/usr/bin/env python3
"""Install the Android SDK, NDK and JDK that .github/build-config.json pins (Linux x86_64 and macOS).

`just android-deps` keeps them in .cache/android, adds Qt for one ABI beside the desktop Qt, and
writes env.sh there, which `just android` reads. The container images install the SDK alone and use
the distribution's JDK; CI does too, on Windows as well, through android_sdk_helper.py. Google's licenses are shown for acceptance unless --accept-licenses is given.
"""

from __future__ import annotations

import argparse
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap
from common.build_config import find_build_config, load_build_config
from common.logging import log_error, log_info, log_ok
from common.net import fetch_release_member
from common.platform import host_arch, is_linux, is_macos, is_windows
from common.proc import run_with_retry
from common.qt import find_qt_tool
from setup.install_qt import install_qt

QT_KITS = {
    "arm64-v8a": "android_arm64_v8a",
    "armeabi-v7a": "android_armv7",
    "x86_64": "android_x86_64",
}
_JDK_PLATFORM = {
    "linux-x86_64": "x64_linux",
    "darwin-x86_64": "x64_mac",
    "darwin-aarch64": "aarch64_mac",
    "windows-x86_64": "x64_windows",
}


def host_platform() -> str:
    """Return the key of this host's digests; Google builds the Linux NDK for x86_64 only."""
    platform = f"{'darwin' if is_macos() else 'linux'}-{host_arch()}"
    if not (is_linux() or is_macos()) or platform not in _JDK_PLATFORM:
        raise RuntimeError("needs Linux on x86_64, or macOS: Google publishes no other NDK")
    return platform


def jdk_asset(tag: str, platform: str) -> str:
    """Name Temurin's archive of the release *tag*, such as jdk-21.0.13.1+2."""
    version = tag.removeprefix("jdk-")
    extension = "zip" if platform.startswith("windows-") else "tar.gz"
    return (
        f"OpenJDK{version.split('.')[0]}U-jdk_{_JDK_PLATFORM[platform]}_hotspot_"
        f"{version.replace('+', '_')}.{extension}"
    )


def install_jdk(root: Path) -> Path:
    """Install the pinned JDK as <root>/<tag> unless it is there, and return its JAVA_HOME."""
    pin = load_build_config()["tools"]["jdk"]
    platform = host_platform()
    home = "Contents/Home" if is_macos() else "."
    java_home = root / pin["tag"] / home
    if (java_home / "bin/javac").is_file():
        return java_home
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=root) as staging:
        url = f"https://github.com/{pin['repository']}/releases/download/{pin['tag']}"
        fetch_release_member(
            f"{url}/{jdk_asset(pin['tag'], platform)}",
            pin["sha256"][platform],
            f"{pin['tag']}/{home}/bin/javac",
            Path(staging),
        )
        shutil.rmtree(root / pin["tag"], ignore_errors=True)
        (Path(staging) / pin["tag"]).rename(root / pin["tag"])
    return java_home


def install_command_line_tools(sdk: Path) -> Path:
    """Install the pinned command-line tools unless they are there, and return sdkmanager."""
    android = load_build_config()["android"]
    version = android["cmdline_tools"]
    host = "mac" if is_macos() else "win" if is_windows() else "linux"
    latest = sdk / "cmdline-tools/latest"
    program = "sdkmanager.bat" if is_windows() else "sdkmanager"
    sdkmanager = latest / "bin" / program
    # Google's own metadata names a revision, not the build number that the pin is.
    marker = latest / ".qgc-version"
    if marker.is_file() and marker.read_text(encoding="utf-8") == version:
        return sdkmanager
    latest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=latest.parent) as staging:
        fetch_release_member(
            f"https://dl.google.com/android/repository/commandlinetools-{host}-{version}_latest.zip",
            android["cmdline_tools_sha256"][host],
            f"cmdline-tools/bin/{program}",
            Path(staging),
        )
        tools = Path(staging) / "cmdline-tools"
        # zipfile drops the executable bits.
        for script in (tools / "bin").iterdir():
            script.chmod(0o755)
        (tools / marker.name).write_text(version, encoding="utf-8")
        shutil.rmtree(latest, ignore_errors=True)
        tools.rename(latest)
    return sdkmanager


def ndk_path(sdk: Path) -> Path:
    return sdk / "ndk" / load_build_config()["android"]["ndk_full_version"]


def install_sdk(sdk: Path, java_home: Path, accept_licenses: bool) -> Path:
    """Install platform-tools, the platform, the build tools and the NDK; return the NDK's path."""
    android = load_build_config()["android"]
    command = [str(install_command_line_tools(sdk)), f"--sdk_root={sdk}"]
    env = {**os.environ, "JAVA_HOME": str(java_home)}
    subprocess.run(
        [*command, "--licenses"],
        env=env,
        input="y\n" * 100 if accept_licenses else None,
        stdout=subprocess.DEVNULL if accept_licenses else None,
        text=True,
        check=False,
    )
    if not (sdk / "licenses/android-sdk-license").is_file():
        raise RuntimeError("the Android SDK license was not accepted (see --accept-licenses)")
    ndk = ndk_path(sdk)

    def remove_partial_ndk() -> None:
        if ndk.exists():
            shutil.rmtree(ndk)

    base = (
        "platform-tools",
        f"platforms;android-{android['platform']}",
        f"build-tools;{android['build_tools']}",
    )
    for packages, before_retry in ((base, None), ((f"ndk;{ndk.name}",), remove_partial_ndk)):
        run_with_retry(
            [*command, *packages],
            env=env,
            max_attempts=3,
            retry_backoff_seconds=15,
            before_retry=before_retry,
            timeout=1800,
        )
    if not ndk.is_dir():
        raise RuntimeError(f"sdkmanager reported success without installing {ndk}")
    return ndk


def install_qt_kit(abi: str, qt_root: Path | None) -> dict[str, str]:
    """Install Qt for *abi* beside the desktop Qt unless it is there; return the presets' variables."""
    qt = load_build_config()["qt"]
    qt_cmake = find_qt_tool("qt-cmake", version=qt["version"], qt_root=qt_root)
    if qt_cmake is None:
        raise RuntimeError("no desktop Qt was found; run `just qt` first")
    desktop = qt_cmake.parent.parent
    kit = desktop.parent / QT_KITS[abi]
    if not (kit / "lib/cmake/Qt6/qt.toolchain.cmake").is_file():
        outdir = desktop.parent.parent
        log_info(f"Installing Qt {qt['version']} for {abi} into {outdir}")
        install_qt("all_os", "android", qt["version"], kit.name, outdir, qt["modules"])
    return {"QT_HOST_PATH": str(desktop), "QT_TARGET_ROOT_DIR": str(kit)}


def environment_script(sdk: Path, java_home: Path, qt: dict[str, str]) -> str:
    """Return the shell script that selects this installation, for the Android CMake presets."""
    android = load_build_config()["android"]
    ndk = ndk_path(sdk)
    variables = {
        "JAVA_HOME": str(java_home),
        "ANDROID_SDK_ROOT": str(sdk),
        "ANDROID_HOME": str(sdk),
        "ANDROID_NDK_ROOT": str(ndk),
        "ANDROID_NDK": str(ndk),
        "ANDROID_BUILD_TOOLS_DIR": str(sdk / "build-tools" / android["build_tools"]),
        "ANDROID_MIN_SDK": android["min_sdk"],
        **qt,
    }
    path = [java_home / "bin", sdk / "cmdline-tools/latest/bin", sdk / "platform-tools"]
    lines = [f"export {name}={shlex.quote(value)}" for name, value in variables.items()]
    lines.append(f'export PATH={shlex.quote(os.pathsep.join(map(str, path)))}:"$PATH"')
    return "\n".join(lines) + "\n"


def system_java_home() -> Path:
    javac = shutil.which("javac")
    if javac is None:
        raise RuntimeError("--system-jdk needs javac on PATH")
    return Path(javac).resolve().parent.parent


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--root",
        type=Path,
        help="Where the defaults below go (default: the clone's .cache/android)",
    )
    parser.add_argument("--sdk-root", type=Path, help="Android SDK (default: <root>/sdk)")
    parser.add_argument("--env-file", type=Path, help="Script to write (default: <root>/env.sh)")
    parser.add_argument("--system-jdk", action="store_true", help="Use the JDK on PATH")
    parser.add_argument("--abi", choices=QT_KITS, help="Also install Qt for this ABI")
    parser.add_argument("--qt-root", type=Path, help="Desktop Qt (default: as tools/configure.py)")
    parser.add_argument(
        "--accept-licenses", action="store_true", help="Accept Google's SDK licenses unseen"
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        host_platform()
        root = (args.root or find_build_config().parents[1] / ".cache/android").absolute()
        sdk = (args.sdk_root or root / "sdk").absolute()
        env_file = args.env_file or root / "env.sh"
        qt = install_qt_kit(args.abi, args.qt_root) if args.abi else {}
        java_home = system_java_home() if args.system_jdk else install_jdk(root)
        install_sdk(sdk, java_home, args.accept_licenses)
        env_file.parent.mkdir(parents=True, exist_ok=True)
        env_file.write_text(environment_script(sdk, java_home, qt), encoding="utf-8")
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        log_error(f"Installing the Android tools failed: {error}")
        return 1
    log_ok(f"Installed the Android SDK in {sdk}; {env_file} selects it")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
