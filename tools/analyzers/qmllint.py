"""qmllint QML linter."""

from __future__ import annotations

import json
import re
from typing import TYPE_CHECKING, ClassVar

from common.logging import log_info, log_warn
from common.proc import MissingToolError, run_captured

from analyzers.base import AnalysisResult

from .reporting import ReportingAnalyzer

if TYPE_CHECKING:
    from pathlib import Path


class QmlLintAnalyzer(ReportingAnalyzer):
    """QML file linter."""

    build_aware: bool = False
    name: ClassVar[str] = "qmllint"
    install_hint: ClassVar[str] = (
        "Install with: Qt SDK or 'sudo apt install qt6-declarative-dev-tools'"
    )

    def run(self, files: list[Path], fix: bool = False) -> AnalysisResult:
        try:
            executable = self.require_qt_tool()
        except MissingToolError as error:
            log_warn(str(error))
            return AnalysisResult(
                tool=self.name, passed=False, execution_error=True, output=str(error)
            )

        if not files:
            log_info("No QML files to lint")
            return AnalysisResult(tool=self.name, passed=True)

        if self.build_aware:
            return self._run_with_types(executable, files)

        log_info(f"Running qmllint on {len(files)} files...")

        issues_found = False
        error_findings = False
        files_with_issues: list[str] = []
        all_output: list[str] = []

        for file in files:
            result = run_captured([executable, "--bare", str(file)])

            output = result.stdout + result.stderr
            error_findings |= bool(re.search(r"^Error:", output, re.MULTILINE))
            if output.strip():
                print(output)
                all_output.append(output)

            if result.returncode != 0:
                issues_found = True
                files_with_issues.append(self.relative_path(file))

        if issues_found:
            log_warn("QML lint issues found")

        return AnalysisResult(
            tool=self.name,
            error_findings=error_findings,
            passed=not issues_found,
            issues=len(files_with_issues),
            output="\n".join(all_output),
            files_checked=len(files),
            files_with_issues=files_with_issues,
        )

    def _run_with_types(self, executable: str, files: list[Path]) -> AnalysisResult:
        """Check *files* against the build's type information and write the pull request reports."""
        imports = self.build_dir / "qml"
        if not any(imports.rglob("*.qmltypes")):
            return AnalysisResult(
                tool=self.name,
                passed=False,
                execution_error=True,
                output="Build QGC first to generate QML module type information",
            )
        log_info(f"Running qmllint on {len(files)} files...")
        # Unqualified access is how most of the existing QML is written.
        result = run_captured(
            [
                executable,
                "-I",
                str(imports),
                *("--import", "warning"),
                *("--missing-property", "warning"),
                *("--missing-type", "warning"),
                *("--unqualified", "disable"),
                *("--json", "-"),
                *map(str, files),
            ]
        )
        try:
            reports = json.loads(result.stdout)["files"]
        except (ValueError, KeyError):
            return AnalysisResult(
                tool=self.name,
                passed=False,
                execution_error=True,
                output=(result.stdout + result.stderr).strip(),
            )
        output = "".join(
            f"{report['filename']}:{finding.get('line', 1)}:{finding.get('column', 1)}: warning: "
            f"{' '.join(finding['message'].split())} [{finding['id']}]\n"
            for report in reports
            for finding in report["warnings"]
        )
        print(output, end="")
        return self._report(output, files)
