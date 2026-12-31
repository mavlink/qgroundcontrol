"""
Include Order Check for QGroundControl

Rejects an include in src/ of a header from a higher folder. tools/configs/include-order.toml lists the
folders from the lowest to the highest and today's exceptions, which must all still be needed.

Usage:
    python3 include_order.py [SOURCE_ROOT]

Exit codes:
    0 - No new include of a higher folder, and no unused exception
    1 - Issues found
"""

from __future__ import annotations

import argparse
import re
import sys
import tomllib
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap

CONFIG = "tools/configs/include-order.toml"
SUFFIXES = frozenset({".h", ".hpp", ".c", ".cc", ".cpp", ".m", ".mm"})
INCLUDE_PATTERN = re.compile(r'^\s*#\s*(?:include|import)\s*["<]([^">]+)[">]')


@dataclass(frozen=True)
class Include:
    """An include of one source file by another; paths are relative to src/."""

    file: str
    line: int
    header: str


def folder(path: str, rank: dict[str, int]) -> str:
    """Use the closest listed parent, keeping unknown top-level folders visible to the check."""
    for parent in PurePosixPath(path).parents:
        if len(parent.parts) <= 1 or str(parent) in rank:
            return str(parent)
    return "."


def find_includes(src: Path) -> list[Include]:
    """Find the includes between files of src/; others, such as Qt's or generated headers, are left out."""
    files = sorted(
        path.relative_to(src).as_posix() for path in src.rglob("*") if path.suffix in SUFFIXES
    )
    by_name = defaultdict(list)
    for file in files:
        by_name[PurePosixPath(file).name].append(file)

    includes = []
    for file in files:
        text = (src / file).read_text(encoding="utf-8", errors="replace")
        for number, line in enumerate(text.splitlines(), 1):
            if not (match := INCLUDE_PATTERN.match(line)):
                continue
            # Every folder can be an include root, so compare the end of the path.
            wanted = PurePosixPath(match[1])
            parts = tuple(part for part in wanted.parts if part not in {".", ".."})
            found = [
                other
                for other in by_name[wanted.name]
                if PurePosixPath(other).parts[-len(parts) :] == parts
            ]
            if found:
                # Prefer the header that shares the most folders with the includer, as a quoted include does.
                includes.append(Include(file, number, max(found, key=lambda o: _shared(file, o))))
    return includes


def _shared(first: str, second: str) -> int:
    count = 0
    for a, b in zip(PurePosixPath(first).parts, PurePosixPath(second).parts, strict=False):
        if a != b:
            break
        count += 1
    return count


def check(src: Path, folders: list[str], exceptions: dict[str, list[str]]) -> list[str]:
    """Return a message for each include of a higher folder that is no exception, and each unused exception."""
    rank = {name: index for index, name in enumerate(folders)}
    allowed = {(file, header) for file, headers in exceptions.items() for header in headers}
    used = set()
    problems = []
    unlisted = set()
    for include in find_includes(src):
        source, target = folder(include.file, rank), folder(include.header, rank)
        if missing := {source, target} - rank.keys():
            unlisted |= missing
        elif rank[target] > rank[source]:
            if (include.file, include.header) in allowed:
                used.add((include.file, include.header))
            else:
                problems.append(
                    f"src/{include.file}:{include.line}: includes {include.header},"
                    f" but {_label(target)} is higher than {_label(source)}"
                )
    problems += [f"{CONFIG}: add {_label(name)} to the folders" for name in sorted(unlisted)]
    problems += [
        f"{CONFIG}: remove the exception for {header} in {file}, which is no longer needed"
        for file, header in sorted(allowed - used)
    ]
    return problems


def _label(name: str) -> str:
    return "src/ itself" if name == "." else f"src/{name}"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Reject includes of higher folders in src/.")
    parser.add_argument(
        "root", nargs="?", type=Path, default=Path(), help="Source root (default: .)"
    )
    args = parser.parse_args(argv)

    config = tomllib.loads((args.root / CONFIG).read_text(encoding="utf-8"))
    problems = check(args.root / "src", config["folders"], config.get("exceptions", {}))
    if problems:
        print("\n".join(problems))
        print(
            f"\nA folder may include only those listed before it in {CONFIG}. Move the code to the higher folder,"
            " or let the lower one offer a signal, callback or interface instead of adding an exception."
        )
    return int(bool(problems))


if __name__ == "__main__":
    raise SystemExit(main())
