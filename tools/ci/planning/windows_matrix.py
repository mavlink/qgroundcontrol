"""The Windows workflow's package legs, for plan_platform.py.

Pull requests skip the cross-compiled ARM64 leg: the native ARM64 leg builds and boots the same code,
and the cross-compiled package is neither booted nor published.
"""

from __future__ import annotations

Leg = dict[str, str | bool]

AMD64_JOB: Leg = {
    "variant": "amd64",
    "hosted_runner": "windows-2022",
    "host": "windows",
    "arch": "win64_msvc2022_64",
    "preset": "Windows",
    "package": "QGroundControl-installer-AMD64",
    "gstreamer": True,
}

ARM64_JOB: Leg = {
    "variant": "arm64",
    "hosted_runner": "windows-11-arm",
    "host": "windows_arm64",
    "arch": "win64_msvc2022_arm64",
    "preset": "Windows-arm64",
    "package": "QGroundControl-installer-ARM64",
    "gstreamer": True,
}

ARM64_CROSS_JOB: Leg = {
    "variant": "arm64-cross",
    "hosted_runner": "windows-2022",
    "host": "windows",
    "arch": "win64_msvc2022_arm64_cross_compiled",
    "preset": "Windows-arm64",
    "package": "QGroundControl-installer-AMD64-ARM64",
    "gstreamer": False,
}


def build_matrix(is_pr: bool) -> list[Leg]:
    """Return the matrix include-list for the given event type."""
    return [AMD64_JOB, ARM64_JOB] if is_pr else [AMD64_JOB, ARM64_JOB, ARM64_CROSS_JOB]
