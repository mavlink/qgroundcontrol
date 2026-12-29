"""moccache --check-include-order: whether searching libc++ first changes which headers moc finds."""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import TYPE_CHECKING

from .core import is_libcxx_dir

if TYPE_CHECKING:
    from collections.abc import Iterator


def _hidden_files(libcxx: str, directory: str) -> Iterator[str]:
    """Files in directory that an include of the same name no longer finds after the move.

    Names are compared without case, as the usual macOS file system does.
    """
    names = {name.lower(): name for name in os.listdir(directory)}
    for name in os.listdir(libcxx):
        # Every library may have a module map; none is included by name
        if name.lower() not in names or name.endswith(".modulemap"):
            continue
        ours, theirs = f"{libcxx}/{name}", f"{directory}/{names[name.lower()]}"
        if os.path.isfile(ours) and os.path.isfile(theirs):
            yield theirs
        elif os.path.isdir(ours) and os.path.isdir(theirs):
            yield from _hidden_files(ours, theirs)


def _moc_include_paths(build_dir: Path) -> Iterator[list[str]]:
    """The include path of each target whose moc runs through this build's launcher."""
    for info_file in build_dir.rglob("*_autogen.dir/AutogenInfo.json"):
        info = json.loads(info_file.read_text(encoding="utf-8"))
        moc = info.get("QT_MOC_EXECUTABLE")
        # Other builds may be nested in this one
        if moc and Path(moc).parent.resolve() == build_dir.resolve():
            yield info["MOC_INCLUDES"]


def check_include_order_main(argv: list[str]) -> int:
    if len(argv) != 1:
        print("moccache: --check-include-order requires a build directory", file=sys.stderr)
        return 2
    moved_past = {
        (directory, earlier)
        for include_path in _moc_include_paths(Path(argv[0]))
        for i, directory in enumerate(include_path)
        if is_libcxx_dir(directory)
        for earlier in include_path[:i]
        if not is_libcxx_dir(earlier) and os.path.isdir(earlier)
    }
    if not moved_past:
        print(f"moccache: no target in {argv[0]} has libc++ in its include path", file=sys.stderr)
        return 1
    hidden = sorted({file for pair in moved_past for file in _hidden_files(*pair)})
    for file in hidden:
        print(f"moccache: moc would find libc++'s header instead of {file}", file=sys.stderr)
    return 1 if hidden else 0
