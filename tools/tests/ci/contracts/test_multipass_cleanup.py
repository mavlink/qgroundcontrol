"""Exercise run_multipass.py with a fake client: VM ownership, launch timeout, and artifact copy."""

from __future__ import annotations

import os
import subprocess
import sys
from typing import TYPE_CHECKING

import pytest

from ..._helpers import REPO_ROOT

if TYPE_CHECKING:
    from pathlib import Path

SCRIPT = REPO_ROOT / "deploy/multipass/run_multipass.py"


def _fake_client(tmp_path: Path, cases: str) -> Path:
    """Put a multipass on tmp_path that logs its arguments to the returned file."""
    mock = tmp_path / "multipass"
    mock.write_text(
        f'#!/bin/sh\nprintf "%s\\n" "$*" >> "$CALL_LOG"\ncase "$1" in\n{cases}esac\n',
        encoding="utf-8",
    )
    mock.chmod(0o755)
    return tmp_path / "calls"


def _run(tmp_path: Path, **env: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(SCRIPT)],
        env={
            **os.environ,
            "PATH": f"{tmp_path}:{os.environ['PATH']}",
            "CALL_LOG": str(tmp_path / "calls"),
            "OUTPUT_DIR": str(tmp_path / "output"),
            "QGC_SOURCE_DIR": "",
            **env,
        },
        capture_output=True,
        text=True,
        check=False,
    )


@pytest.mark.parametrize(
    ("exists", "launch_rc", "expected_rc", "deleted"),
    [(True, 0, 1, False), (False, 7, 7, False), (False, 0, 8, True)],
)
def test_cleanup_only_owns_successfully_created_vm(
    tmp_path: Path, exists: bool, launch_rc: int, expected_rc: int, deleted: bool
) -> None:
    log = _fake_client(
        tmp_path,
        f"info) exit {0 if exists else 1};;\n"
        f"launch) exit {launch_rc};;\n"
        "exec) exit 8;;\n",
    )
    assert _run(tmp_path, MP_NAME="existing-user-vm").returncode == expected_rc
    calls = log.read_text().splitlines()
    assert ("delete --purge existing-user-vm" in log.read_text()) is deleted
    # The launch waits longer than multipass's default.
    assert all("--timeout 900" in call for call in calls if call.startswith("launch"))
    assert any(call.startswith("launch") for call in calls) is not exists


def test_artifact_is_staged_under_home_then_moved_to_output(tmp_path: Path) -> None:
    # The root snap client may write only under the caller's home, not the runner's workspace.
    home = tmp_path / "home"
    home.mkdir()
    log = _fake_client(
        tmp_path,
        "info) exit 1;;\n"
        'exec) [ "$5" = qgc-appimage-path ] && echo /home/ubuntu/QGC.AppImage; exit 0;;\n'
        'transfer) printf appimage > "${3%/}/QGC.AppImage";;\n',
    )
    output = tmp_path / "output"
    result = _run(tmp_path, HOME=str(home))
    assert result.returncode == 0, result.stderr
    (transfer,) = (line for line in log.read_text().splitlines() if line.startswith("transfer"))
    assert transfer.split()[-1].startswith(f"{home}/qgc-out-")
    assert (output / "QGC.AppImage").read_text() == "appimage"
    assert list(home.iterdir()) == []
