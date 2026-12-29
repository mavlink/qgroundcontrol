"""Check whether searching libc++ first changes which headers moc finds."""

from __future__ import annotations

import os
import sys
from pathlib import Path
from typing import TYPE_CHECKING

from .core import _FRAMEWORKS, is_libcxx_dir

if TYPE_CHECKING:
    from collections.abc import Iterable, Iterator


def _names(directory: str) -> list[str]:
    try:
        return os.listdir(directory)
    except (FileNotFoundError, NotADirectoryError):
        return []


def _hidden_files(libcxx: str, directories: Iterable[str]) -> Iterator[str]:
    """Files moc would no longer find after moving libc++ ahead of these directories.

    Names are compared without case, as the usual macOS file system does.
    """
    # List libc++ once for the entire include path. Only descend into matching directories.
    names = {n.casefold(): n for n in _names(libcxx) if not n.endswith(".modulemap")}
    for directory in directories:
        framework = directory.endswith(_FRAMEWORKS)
        parent = directory.removesuffix(_FRAMEWORKS)
        for name in _names(parent):
            if framework and not name.endswith(".framework"):
                continue
            match = names.get((name.removesuffix(".framework") if framework else name).casefold())
            if match is None:
                continue
            ours = f"{libcxx}/{match}"
            theirs = f"{parent}/{name}" + ("/Headers" if framework else "")
            if os.path.isfile(ours) and os.path.isfile(theirs):
                yield theirs
            elif os.path.isdir(ours) and os.path.isdir(theirs):
                yield from _hidden_files(ours, [theirs])


def _moved_past(include_paths: Iterable[list[str]]) -> dict[str, set[str]]:
    """The directories each libc++ directory moves ahead of, across one or more moc runs."""
    moved: dict[str, set[str]] = {}
    for include_path in include_paths:
        earlier = set()
        for directory in include_path:
            if is_libcxx_dir(directory):
                if earlier:
                    moved.setdefault(directory, set()).update(earlier)
            elif directory.endswith(".framework"):
                earlier.add(os.path.dirname(directory) + _FRAMEWORKS)
            else:
                earlier.add(directory)
    return moved


def can_search_libcxx_first(include_path: list[str]) -> bool:
    try:
        return not any(
            any(_hidden_files(libcxx, dirs)) for libcxx, dirs in _moved_past([include_path]).items()
        )
    except OSError:
        return False


def _moc_include_paths(build_dir: Path) -> Iterator[list[str]]:
    """The include path of each target whose moc runs through this build's launcher."""
    import json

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
    moved_past = _moved_past(_moc_include_paths(Path(argv[0])))
    if not moved_past:
        print(f"moccache: no target in {argv[0]} has libc++ in its include path", file=sys.stderr)
        return 1
    hidden = sorted({file for pair in moved_past.items() for file in _hidden_files(*pair)})
    for file in hidden:
        print(f"moccache: moc would find libc++'s header instead of {file}", file=sys.stderr)
    return 1 if hidden else 0
