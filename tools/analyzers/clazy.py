"""Qt-specific Clazy analysis using the configured compilation database."""

import os
from typing import ClassVar

from .compiler import CompilerAnalyzer


class ClazyAnalyzer(CompilerAnalyzer):
    name: ClassVar[str] = "clazy"
    executable: ClassVar[str] = "clazy-standalone"
    install_hint: ClassVar[str] = (
        "Run tools/setup/install_analysis_tools.py and source its env.sh for CI's Clazy."
    )
    # Off because here they report ordinary code: logging categories and other static Qt objects, and
    # the QtQmlIntegration include that every QML type uses (the check is named no-module-include).
    CHECKS: ClassVar[str] = (
        "level1,connect-non-signal,lambda-in-connect,overridden-signal,"
        "no-non-pod-global-static,no-no-module-include"
    )
    arguments: ClassVar[tuple[str, ...]] = (f"--checks={CHECKS}",)

    def _config_inputs(self) -> tuple[str, ...]:
        # Clazy also reads checks and options from CLAZY_* environment variables.
        return tuple(
            f"{name}={value}"
            for name, value in sorted(os.environ.items())
            if name.startswith("CLAZY_")
        )
