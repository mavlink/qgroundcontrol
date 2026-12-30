"""Select a configure preset without importing any build dependencies."""

from __future__ import annotations

import argparse
import os

LOCAL_PRESETS = {
    "Debug": "default",
    "Release": "default-release",
    "RelWithDebInfo": "default-relwithdebinfo",
    "MinSizeRel": "default-minsizerel",
}
LINUX_PRESETS = {
    "Release": "Linux",
    "Debug": "Linux-debug",
    "RelWithDebInfo": "Linux-relwithdebinfo",
}
ANDROID_PRESETS = {"Release": "Android", "Debug": "Android-debug"}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--android", action="store_true")
    args = parser.parse_args()
    presets = ANDROID_PRESETS if args.android else LOCAL_PRESETS
    build_type = os.environ.get("BUILD_TYPE", "Debug")
    if build_type not in presets:
        parser.error(f"BUILD_TYPE must be one of {', '.join(presets)}")
    print(presets[build_type])
