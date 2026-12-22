"""Tests for tools/qgc_tools/build_artifacts.py."""

from __future__ import annotations

import pytest
from qgc_tools.build_artifacts import (
    PUBLISHED_BUILDS,
    RETIRED_BUILD_NAMES,
    is_distributable_artifact,
    is_public_name,
)


@pytest.mark.parametrize(
    ("name", "expected"),
    [
        ("QGroundControl-x86_64", True),
        ("QGroundControl-linux-arm64-v8a-armeabi-v7a-aab", True),
        ("Custom-QGroundControl", True),
        ("qgc-binary-linux", True),
        ("coverage-report", False),
        ("test-results-linux-coverage-unit", False),
        ("emulator-diagnostics-34", False),
        ("sbom-QGroundControl-x86_64", False),
        ("build-profile-abc", False),
    ],
)
def test_distributable_artifacts_are_packages(name: str, expected: bool) -> None:
    assert is_distributable_artifact(name) is expected


def test_a_retired_name_is_one_that_is_no_longer_published() -> None:
    assert not RETIRED_BUILD_NAMES & {build.name for build in PUBLISHED_BUILDS}


@pytest.mark.parametrize(
    "name",
    [
        "",
        "../QGroundControl.dmg",
        "builds/QGroundControl.dmg",
        "QGroundControl.dmg/..",
        "..\\QGroundControl.exe",
        "QGroundControl..dmg",
        "QGroundControl-.dmg",
        "QGroundControl.dmg\n",
        "QGroundControl x86_64.AppImage",
        "QGroundControl.dmg.sha256",
        "QGroundControl.build.json",
        "QGroundControl.sh",
        "qgroundcontrol.dmg",
        "Custom-QGroundControl.dmg",
        "published.json",
        "QGroundControl-\u00e9.dmg",
    ],
)
def test_names_that_are_not_a_package_are_never_public(name: str) -> None:
    assert not is_public_name(name)
