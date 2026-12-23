#!/usr/bin/env python3
"""Fail early when Apple refuses to notarize for the signing account.

An expired developer agreement or password otherwise shows only after the whole build, when the
bundle is submitted. Reads the account from the variables that SignMacBundle.cmake uses. Any other
failure only warns, since the submission may still work.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import gh_error, gh_warning
from common.proc import run_captured

REFUSED = re.compile(r"HTTP status code: 40[13]\b.*")
TIMEOUT_SECONDS = 120


def main(argv: list[str] | None = None) -> int:
    argparse.ArgumentParser(description=__doc__).parse_args(argv)
    # Listing past submissions takes the same account checks as a new one and changes nothing.
    command = ["xcrun", "notarytool", "history"]
    for option, variable in (
        ("--apple-id", "USERNAME"),
        ("--password", "PASSWORD"),
        ("--team-id", "TEAM_ID"),
    ):
        command += [option, os.environ[f"QGC_MACOS_NOTARIZATION_{variable}"]]
    try:
        result = run_captured(command, timeout=TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        gh_warning(f"Apple's notary service did not answer within {TIMEOUT_SECONDS}s")
        return 0
    if result.returncode == 0:
        print("Apple accepts the notarization account")
        return 0
    output = f"{result.stdout}\n{result.stderr}".strip()
    if refused := REFUSED.search(output):
        gh_error(refused[0], title="Apple refuses to notarize for this account")
        return 1
    gh_warning(f"Cannot check the notarization account: {output[-500:]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
