"""macOS installer: the locked build tools and the pinned ccache, so nothing comes from Homebrew."""

from __future__ import annotations

import subprocess

from . import _common as _c


def install_macos(dry_run: bool = False) -> bool:
    """Install CMake, Ninja, just and ccache into tools/.venv.

    Xcode provides Git and the compiler. At configure time CMake downloads create-dmg and the GStreamer
    SDK, and reads the SDK with the environment's pkgconf.
    """
    from qgc_tools.python_env import environment_path
    from setup import install_ccache

    _c.log_info("Installing macOS dependencies...")
    if not _c.install_build_tools(dry_run):
        return False

    prefix = environment_path()
    if dry_run:
        print(f"  Would install the pinned ccache into {prefix}")
        return True
    try:
        install_ccache.install(prefix)
    except (OSError, KeyError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        _c.log_error(f"Installing ccache failed: {error}")
        return False

    print("\nmacOS dependencies installed successfully!")
    return True


__all__ = ["install_macos"]
