"""cppcheck, for bugs that clang-tidy's checks miss."""

from __future__ import annotations

import os
from typing import TYPE_CHECKING, ClassVar

from common.file_traversal import find_cpp_files
from common.proc import run_captured

from analyzers.base import AnalysisResult

from .reporting import ReportingAnalyzer

if TYPE_CHECKING:
    from pathlib import Path


class CppcheckAnalyzer(ReportingAnalyzer):
    """Checks all of src/, which takes seconds, and reports the findings in the selected files.

    It needs no build or compilation database: cppcheck knows Qt's classes itself, and
    ``MACROS`` defines the macros that it could not parse.
    """

    name: ClassVar[str] = "cppcheck"
    install_hint: ClassVar[str] = "Install with: sudo apt install cppcheck"
    MACROS: ClassVar[str] = "tools/configs/cppcheck.h"
    # Reported for ordinary code here; tools/analyzers/README.md says what.
    SUPPRESSED: ClassVar[tuple[str, ...]] = (
        "dangerousTypeCast",
        "duplInheritedMember",
        "noCopyConstructor",
        "noOperatorEq",
        "virtualCallInConstructor",
    )

    def _sources(self) -> list[Path]:
        return sorted(find_cpp_files([self.repo_root / "src"]))

    def _command(self) -> list[str]:
        include_dirs = sorted(
            {self.relative_path(file.parent) for file in self._sources() if file.suffix == ".h"}
        )
        return [
            "cppcheck",
            "--quiet",
            "--enable=warning",
            "--library=qt",
            "--language=c++",
            "--std=c++20",
            "--max-configs=1",
            "--inline-suppr",
            f"--include={self.MACROS}",
            *(f"--suppress={check}" for check in self.SUPPRESSED),
            f"-j{os.cpu_count() or 1}",
            # Every finding is advisory, whatever severity cppcheck gives it.
            "--template={file}:{line}:{column}: warning: {message} [{id}]",
            "--template-location=",
            *(f"-I{path}" for path in include_dirs),
            "--file-list=-",
        ]

    def run(self, files: list[Path], fix: bool = False) -> AnalysisResult:
        if not files:
            return AnalysisResult(tool=self.name, passed=True, skipped=True)
        if not self.require_tool("cppcheck"):
            return AnalysisResult(tool=self.name, passed=False, execution_error=True)
        sources = [file for file in self._sources() if file.suffix in {".cc", ".cpp"}]
        result = run_captured(
            self._command(),
            cwd=self.repo_root,
            input_text="".join(f"{self.relative_path(source)}\n" for source in sources),
        )
        if result.returncode:
            return AnalysisResult(
                tool=self.name,
                passed=False,
                execution_error=True,
                output=(result.stdout + result.stderr).strip(),
            )
        selected = {self.relative_path(file) for file in files}
        output = "".join(
            f"{line}\n"
            for line in dict.fromkeys(result.stderr.splitlines())
            if line.partition(":")[0] in selected
        )
        print(output, end="")
        return self._report(output, files)
