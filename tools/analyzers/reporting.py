"""The reports of an analyzer whose findings appear on pull requests.

``analysis_diagnostics.py`` describes ``<tool>-diagnostics.json`` and reads it back;
``<tool>-timings.json`` lists the analyzed files.
"""

from __future__ import annotations

import itertools
import os
import re
import subprocess
from pathlib import Path
from typing import TYPE_CHECKING, Any, TypedDict

from common.analysis_diagnostics import DIAGNOSTICS_SUFFIX, MAX_CONTEXT_CHARS, MAX_MESSAGE_CHARS
from common.git import changed_ranges, diff_base, pr_diff_refs, run_git
from common.io import write_json

from analyzers.base import AnalysisResult, AnalyzerBase

if TYPE_CHECKING:
    from collections.abc import Collection

# A header's diagnostics repeat in every translation unit that includes it.
_DIAGNOSTIC = re.compile(
    r"^(?P<path>.+?):(?P<line>\d+):(?P<column>\d+): (?P<severity>warning|error|fatal error): "
    r"(?P<message>.*?)(?: \[(?P<check>[^\]\n]+)\])?$",
    re.MULTILINE,
)

Diagnostic = tuple[str, int, int, str, str]
"""One diagnostic location: file, line, column, severity, and check name."""

Messages = dict[str, str]
"""Each distinct message at one diagnostic location, mapped to the source excerpt under it."""

# The source excerpt clang prints under a diagnostic: numbered code, caret, and fix-it lines.
_EXCERPT_LINE = re.compile(r"^\s*(?:\d+\s*)?\|")
_EXCERPT_LINES = 4


class FileTiming(TypedDict):
    file: str
    seconds: float
    status: str
    cached: bool


class ReportingAnalyzer(AnalyzerBase):
    """An analyzer that writes its findings, in the compilers' format, for pull request reports."""

    shard: int = 1

    def _diagnostic_file(self, path: str) -> str:
        """Name a diagnostic's file relative to the checkout, or to the build tree as build/..."""
        resolved = Path(os.path.normpath(path))
        for base, prefix in ((self.repo_root, ""), (self.build_dir, "build/")):
            try:
                return prefix + resolved.relative_to(base).as_posix()
            except ValueError:
                continue
        return resolved.as_posix()

    def _diagnostics(self, output: str) -> dict[Diagnostic, Messages]:
        """Map each of the output's diagnostics (file, location, severity, check) to its messages
        and the source excerpt printed under each.

        One location can carry different messages, e.g. a shared header's missing include as each
        translation unit's macros select it; identical repeats collapse.
        """
        found: dict[Diagnostic, Messages] = {}
        for match in _DIAGNOSTIC.finditer(output):
            start = match.end() + 1
            following = output[start : start + MAX_CONTEXT_CHARS].split("\n", _EXCERPT_LINES)
            excerpt = list(itertools.takewhile(_EXCERPT_LINE.match, following[:_EXCERPT_LINES]))
            identity = (
                self._diagnostic_file(match["path"]),
                int(match["line"]),
                int(match["column"]),
                # A fatal error, such as a missing header, is an error at its #include.
                "error" if match["severity"] == "fatal error" else match["severity"],
                match["check"] or "",
            )
            found.setdefault(identity, {}).setdefault(
                match["message"][:MAX_MESSAGE_CHARS], "\n".join(excerpt)[:MAX_CONTEXT_CHARS]
            )
        return found

    def _changed_lines(self, files: set[str]) -> dict[str, list[tuple[int, int]] | None] | None:
        """Map each of *files* that the pull request changed to its changed line ranges.

        A None range list means the whole file is new. Returns None outside a pull request
        (PR_HEAD_SHA unset) or without a usable diff base.
        """
        head = os.environ.get("PR_HEAD_SHA")
        if not head:
            return None
        refs = pr_diff_refs(os.environ.get("PR_BASE_SHA"), head, cwd=self.repo_root)
        if refs is None:
            return None
        try:
            base = diff_base(*refs, cwd=self.repo_root)
            if base is None:
                return None
            names = run_git(
                "diff", "--name-only", "--no-renames", base, cwd=self.repo_root, check=True
            ).stdout.splitlines()
            return {
                name: changed_ranges(name, base, cwd=self.repo_root)
                for name in sorted(files.intersection(names))
            }
        except subprocess.CalledProcessError as exc:
            print(f"Cannot diff {refs[0]}..{refs[1]}; changed lines are not reported: {exc}")
            return None

    def _analyzed_commit(self) -> str:
        """Return the checked-out commit whose line numbers the diagnostics use, or ''.

        On a pull request that is GitHub's merge commit (GITHUB_SHA), not the PR head.
        """
        if sha := os.environ.get("GITHUB_SHA", "").strip():
            return sha
        try:
            head = run_git("rev-parse", "--verify", "--quiet", "HEAD", cwd=self.repo_root)
        except OSError:
            return ""
        return head.stdout.strip()

    def _write_diagnostics(self, diagnostics: dict[Diagnostic, Messages]) -> None:
        """Write each unique diagnostic once; reports merge shards by the same identity.

        ``commit`` names the analyzed checkout. In a pull request, ``changed`` repeats the
        diagnostics on the lines it changed, once per message, each followed by its message and
        source excerpt.
        """
        by_file: dict[str, list[list[int | str]]] = {}
        details: dict[str, list[Messages]] = {}
        for (file, line, column, severity, check), messages in sorted(diagnostics.items()):
            by_file.setdefault(file, []).append([line, column, severity, check])
            details.setdefault(file, []).append(messages)
        report: dict[str, Any] = {"tool": self.name, "shard": self.shard, "diagnostics": by_file}
        if commit := self._analyzed_commit():
            report["commit"] = commit
        changed_lines = self._changed_lines(set(by_file))
        if changed_lines is not None:
            changed = {
                file: [
                    [*row, message, excerpt]
                    for row, messages in zip(by_file[file], details[file], strict=True)
                    if ranges is None or any(start <= int(row[0]) <= end for start, end in ranges)
                    for message, excerpt in sorted(messages.items())
                ]
                for file, ranges in changed_lines.items()
            }
            report["changed"] = {file: rows for file, rows in changed.items() if rows}
        write_json(self.build_dir / f"{self.name}{DIAGNOSTICS_SUFFIX}", report, indent=None)

    def _report(self, output: str, files: Collection[Path]) -> AnalysisResult:
        """Write the reports for *output*, one run's findings in *files*, and return its result."""
        names = sorted(self.relative_path(file) for file in files)
        diagnostics = self._diagnostics(output)
        affected = {file for file, *_ in diagnostics}
        self._write_diagnostics(diagnostics)
        write_json(
            self.build_dir / f"{self.name}-timings.json",
            {
                "tool": self.name,
                "files": [
                    {"file": name, "status": "findings" if name in affected else "passed"}
                    for name in names
                ],
            },
        )
        return AnalysisResult(
            tool=self.name,
            passed=not diagnostics,
            issues=len(affected),
            files_checked=len(names),
            files_with_issues=sorted(affected),
            output=output,
        )
