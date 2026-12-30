"""What Ninja builds again after nothing, the configuration, or one source file changed.

Elapsed times are only reported. The checks look at which outputs Ninja's log says it built.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING

from common.cmake import read_cache_dict
from common.format import format_list
from common.proc import run_captured

from .build_profile import parse_ninja_log

if TYPE_CHECKING:
    from collections.abc import Iterable

__all__ = [
    "BuildFailed",
    "CheckResult",
    "CommandChanges",
    "NinjaTree",
    "check_edit",
    "check_reconfigure",
    "check_unchanged",
    "compare_commands",
]

# Decides only what a configure prints.
MESSAGE_SWITCH = "QGC_VERBOSE_CONFIGURE"

# CMake looks for new files that match its globs at the start of every build.
_ALWAYS_RUNS = "CMakeFiles/cmake.verify_globs"
_PROBE = b"\n// Added by tools/check_incremental_build.py\n"
_GENERATED_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".hxx", ".qml", ".qrc"}
# AUTOMOC looks through a target's sources again after an edit or a configure, and leaves its output
# alone if the classes are the same.
_MOC_SCAN = re.compile(r"_autogen/(?:timestamp|deps|mocs_compilation\w*\.cpp)$|(?:^|/)meta_types/")


class BuildFailed(RuntimeError):
    """A command that the check needs did not succeed."""


@dataclass(frozen=True)
class CommandChanges:
    """Compile commands, by object file, that differ between two configures."""

    added: list[str]
    removed: list[str]
    changed: list[str]

    def __bool__(self) -> bool:
        return bool(self.added or self.removed or self.changed)

    def __str__(self) -> str:
        return (
            f"{len(self.added)} added, {len(self.removed)} removed, {len(self.changed)} changed"
            f" ({format_list([*self.added, *self.removed, *self.changed])})"
            if self
            else "the same"
        )


@dataclass
class CheckResult:
    """One check: what it did, what is wrong, and how long the build took."""

    name: str
    seconds: float
    summary: str
    problems: list[str] = field(default_factory=list)


@dataclass
class _Node:
    """A file in Ninja's build graph."""

    rule: str = ""
    # Those whose change makes the file out of date.
    inputs: set[str] = field(default_factory=set)
    users: set[str] = field(default_factory=set)


class NinjaTree:
    """A configured build directory of CMake's Ninja generator."""

    def __init__(self, build_dir: Path) -> None:
        self.path = Path(os.path.realpath(build_dir))
        cache = self.path / "CMakeCache.txt"
        if not cache.is_file():
            raise BuildFailed(f"{build_dir} is not a configured build directory")
        self.cache = read_cache_dict(cache)
        if self.cache.get("CMAKE_GENERATOR") != "Ninja":
            raise BuildFailed(f"{build_dir} does not use the Ninja generator")
        self.source = Path(self.cache["CMAKE_HOME_DIRECTORY"])

    def _run(self, *command: str) -> str:
        result = run_captured(list(command))
        if result.returncode != 0:
            output = "\n".join(f"{result.stdout}\n{result.stderr}".strip().splitlines()[-40:])
            raise BuildFailed(f"{subprocess.list2cmdline(command)} failed:\n{output}")
        return result.stdout

    def ninja(self, *args: str) -> str:
        return self._run(self.cache["CMAKE_MAKE_PROGRAM"], "-C", str(self.path), *args)

    def configure(self, *args: str) -> None:
        self._run(self.cache["CMAKE_COMMAND"], *args, str(self.path))

    def relative(self, output: str) -> str:
        """Name an output relative to the build directory, with forward slashes."""
        name = output.replace("\\", "/")
        return name.removeprefix(f"{self.path.as_posix()}/")

    def build(self) -> tuple[set[str], float]:
        """Build everything and return the outputs whose commands ran, and the elapsed seconds."""
        # Otherwise Ninja may rewrite the log when it starts, and the new entries could not be told apart.
        self.ninja("-t", "recompact")
        before = len(self._logged_outputs())
        start = time.monotonic()
        self.ninja()
        seconds = time.monotonic() - start
        return set(self._logged_outputs()[before:]) - {_ALWAYS_RUNS}, seconds

    def built_outputs(self) -> set[str]:
        """Every output that Ninja has built in this directory."""
        return set(self._logged_outputs())

    def _logged_outputs(self) -> list[str]:
        log = self.path / ".ninja_log"
        # A directory that was never built has none.
        edges = parse_ninja_log(log) if log.is_file() else []
        return [self.relative(edge.output) for edge in edges]

    def _compile_database(self) -> list[dict[str, str]]:
        return json.loads((self.path / "compile_commands.json").read_text(encoding="utf-8"))

    def commands(self) -> dict[str, str]:
        """Compile commands by object file, without the path of this build directory."""
        return {
            self.relative(entry["output"]): entry["command"].replace(str(self.path), "<build>")
            for entry in self._compile_database()
        }

    def objects_of(self, source: Path) -> set[str]:
        """The object files compiled from *source* alone."""
        wanted = os.path.realpath(source)
        return {
            self.relative(entry["output"])
            for entry in self._compile_database()
            if os.path.realpath(Path(entry["directory"], entry["file"])) == wanted
        }

    def dependents(self, outputs: Iterable[str]) -> dict[str, str]:
        """Map everything out of date once *outputs* change to the Ninja rule that builds it."""
        found = {name: node.rule for name, node in self._query(sorted(outputs)).items()}
        pending = sorted(found)
        while pending:
            users: set[str] = set()
            for node in self._query(pending).values():
                users |= node.users - found.keys()
            nodes = self._query(sorted(users))
            stale = {name: node.rule for name, node in nodes.items() if node.inputs & found.keys()}
            found |= stale
            pending = sorted(stale)
        return found

    def _query(self, names: list[str]) -> dict[str, _Node]:
        nodes: dict[str, _Node] = {}
        # A command line has room for about 32,000 characters on Windows.
        for start in range(0, len(names), 100):
            node, listed = _Node(), set[str]()
            for line in self.ninja("-t", "query", *names[start : start + 100]).splitlines():
                name = self.relative(line.strip())
                if line.startswith("  input:"):
                    node.rule, listed = line.split()[-1], node.inputs
                elif line.startswith("  outputs:"):
                    listed = node.users
                elif not line.startswith(" "):
                    node = nodes.setdefault(self.relative(line.removesuffix(":")), _Node())
                # An order-only input ("||") must exist first, but a change to it rebuilds nothing.
                elif not name.startswith("|| "):
                    listed.add(self.relative(name.removeprefix("| ")))
        return nodes

    def generated_files(self) -> dict[str, str]:
        """Hash the source files that the configure and the build wrote."""
        return {
            path.relative_to(self.path).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in self.path.rglob("*")
            if path.suffix in _GENERATED_SUFFIXES and path.is_file()
        }


def compare_commands(before: dict[str, str], after: dict[str, str]) -> CommandChanges:
    return CommandChanges(
        added=sorted(after.keys() - before.keys()),
        removed=sorted(before.keys() - after.keys()),
        changed=sorted(
            name for name in before.keys() & after.keys() if before[name] != after[name]
        ),
    )


def check_unchanged(tree: NinjaTree) -> CheckResult:
    """A build right after a build has nothing to do."""
    tree.build()
    ran, seconds = tree.build()
    result = CheckResult("Unchanged build", seconds, "nothing ran")
    if ran:
        result.problems.append(f"built again: {format_list(sorted(ran))}")
    return result


def check_reconfigure(tree: NinjaTree) -> CheckResult:
    """Another configure, which changes only what CMake prints, compiles and links nothing."""
    # Qt orders a program's QML plugins differently in the first configure of a directory than later.
    tree.configure()
    tree.build()
    value = tree.cache.get(MESSAGE_SWITCH, "OFF")
    commands, generated = tree.commands(), tree.generated_files()
    try:
        tree.configure(f"-D{MESSAGE_SWITCH}={'OFF' if value == 'ON' else 'ON'}")
        ran, seconds = tree.build()
        changes = compare_commands(commands, tree.commands())
        after = tree.generated_files()
    finally:
        tree.configure(f"-D{MESSAGE_SWITCH}={value}")

    result = CheckResult(
        f"Reconfigure with another {MESSAGE_SWITCH}",
        seconds,
        f"{len(commands)} compile commands and {len(generated)} generated files unchanged",
    )
    if changes:
        result.problems.append(f"compile commands: {changes}")
    contents = compare_commands(generated, after)
    if contents:
        result.problems.append(f"generated files: {contents}")
    if rebuilt := sorted(name for name in ran if not _MOC_SCAN.search(name)):
        result.problems.append(f"built again: {format_list(rebuilt)}")
    return result


def check_edit(tree: NinjaTree, source: Path) -> CheckResult:
    """An edit to one source file compiles that file and links what contains it, nothing else."""
    tree.build()
    path = tree.source / source
    objects = tree.objects_of(path)
    if not objects:
        raise BuildFailed(
            f"{tree.path} does not compile {source} on its own (is it a unity build?)"
        )
    dependents = tree.dependents(objects)
    built = tree.built_outputs()
    # CMake's names for the rules that archive or link.
    linked = sorted(
        name for name, rule in dependents.items() if "_LINKER__" in rule and name in built
    )

    content = path.read_bytes()
    try:
        path.write_bytes(content + _PROBE)
        ran, seconds = tree.build()
    finally:
        path.write_bytes(content)

    result = CheckResult(
        f"Edit {source.as_posix()}",
        seconds,
        f"{len(objects)} compiled, {len(linked)} linked ({format_list(linked)})",
    )
    if extra := sorted(name for name in ran - dependents.keys() if not _MOC_SCAN.search(name)):
        result.problems.append(f"built without need: {format_list(extra)}")
    if missing := sorted(objects.union(linked) - ran):
        result.problems.append(f"not built again: {format_list(missing)}")
    return result
