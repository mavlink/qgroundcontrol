"""Tests for check_notarization.py and its place in the macOS workflow."""

from __future__ import annotations

import subprocess

import pytest
from ci.packaging import check_notarization as mod

from ..._helpers import completed, load_workflow

AGREEMENT = (
    "Error: HTTP status code: 403. A required agreement is missing or has expired. This request"
    " requires an in-effect agreement that has not been signed or has expired."
)


@pytest.mark.parametrize(
    ("result", "code", "annotation"),
    [
        (completed("No submission history."), 0, ""),
        (completed("", 1, AGREEMENT), 1, "::error"),
        (completed("", 1, "Error: HTTP status code: 401. Invalid credentials."), 1, "::error"),
        (completed("", 1, "Error: HTTP status code: 500. Internal error."), 0, "::warning"),
        (completed("", 1, "Error: The Internet connection appears to be offline."), 0, "::warning"),
        (subprocess.TimeoutExpired("xcrun", 120), 0, "::warning"),
    ],
    ids=["accepted", "agreement", "credentials", "server-error", "offline", "timeout"],
)
def test_only_a_refused_account_fails_the_build(
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
    result: subprocess.CompletedProcess[str] | Exception,
    code: int,
    annotation: str,
) -> None:
    for name in ("USERNAME", "PASSWORD", "TEAM_ID"):
        monkeypatch.setenv(f"QGC_MACOS_NOTARIZATION_{name}", f"secret-{name}")

    def run(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
        assert command[:3] == ["xcrun", "notarytool", "history"]
        assert command[command.index("--password") + 1] == "secret-PASSWORD"
        if isinstance(result, Exception):
            raise result
        return result

    monkeypatch.setattr(mod, "run_captured", run)
    assert mod.main([]) == code
    output = "".join(capsys.readouterr())
    assert annotation in output
    assert ("::" in output) == bool(annotation)
    assert "secret-" not in output


def test_signed_builds_check_the_account_before_building() -> None:
    steps = load_workflow("macos.yml")["jobs"]["build"]["steps"]
    names = [step.get("name") for step in steps]
    check = steps[names.index("Check notarization account")]
    bundle = steps[names.index("Create app bundle")]
    assert check["if"] == "env.MACOS_SIGN == 'true'"
    assert names.index("Check notarization account") < names.index("Build Setup")
    for name, value in check["env"].items():
        # The bundle step also runs unsigned, without the secrets.
        assert value.removeprefix("${{ ").removesuffix(" }}") in bundle["env"][name]
