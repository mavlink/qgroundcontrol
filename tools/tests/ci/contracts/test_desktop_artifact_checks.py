"""windows.yml audits the install its installer test leaves, and runs the tests of a Debug build."""

from __future__ import annotations

import json
import re

from ..._helpers import REPO_ROOT, get_steps, load_workflow
from .._workflows import local_action


def test_dll_audit_reads_the_install_directory_the_installer_test_exports() -> None:
    steps = get_steps(load_workflow("windows.yml"), "build")
    (audit,) = (step for step in steps if "pe_dependency_audit.py" in step.get("run", ""))
    (variable,) = re.findall(r'--install-dir "\$\{(\w+)\}"', audit["run"])
    installer_test = (REPO_ROOT / "deploy/windows/verify-installer.ps1").read_text(encoding="utf-8")
    assert f'"{variable}=$installDir" | Out-File -FilePath $env:GITHUB_ENV' in installer_test


def test_windows_runs_every_test_of_a_debug_build_with_gstreamer() -> None:
    steps = get_steps(load_workflow("windows.yml"), "debug-tests")
    (configure,) = (step for step in steps if local_action(step) == "cmake-configure")
    name = configure["with"]["preset"]
    presets = json.loads((REPO_ROOT / "cmake/presets/Windows.json").read_text(encoding="utf-8"))
    (preset,) = (entry for entry in presets["configurePresets"] if entry["name"] == name)
    assert preset["inherits"] == ["Windows-debug"]
    assert preset["cacheVariables"]["QGC_ENABLE_GST_VIDEOSTREAMING"] == "ON"
    (tests,) = (step for step in steps if local_action(step) == "test-phase")
    assert "exclude-labels" not in tests["with"]
