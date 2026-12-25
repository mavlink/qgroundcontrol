"""macOS installer: the locked build tools and the pinned ccache, so nothing comes from Homebrew."""

from __future__ import annotations

from . import _common as _c


def install_macos(dry_run: bool = False) -> bool:
    """Install CMake, Ninja, just and ccache into tools/.venv.

    Xcode provides Git and the compiler. At configure time CMake downloads create-dmg and the GStreamer
    SDK, and reads the SDK with the environment's pkgconf.
    """
    _c.log_info("Installing macOS dependencies...")
    if not _c.install_build_tools(dry_run) or not _c.install_ccache(dry_run):
        return False

    print("\nmacOS dependencies installed successfully!")
    return True


__all__ = ["install_macos"]
