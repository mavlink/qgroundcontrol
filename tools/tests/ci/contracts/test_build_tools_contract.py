"""CI builds with the tools that tools/uv.lock locks, and Renovate tracks every pin in build-config."""

from __future__ import annotations

import fnmatch
import json
import re
from typing import Any

import pytest
from common.build_config import lookup_dotted
from common.tool_version import uv_lock_version
from packaging.version import Version

from ..._helpers import REPO_ROOT, evaluate_expression, get_steps, load_action
from .._workflows import local_action, step_groups, uses_action

CONFIG = json.loads((REPO_ROOT / ".github/build-config.json").read_text(encoding="utf-8"))
RENOVATE = json.loads((REPO_ROOT / ".github/renovate.json").read_text(encoding="utf-8"))


def test_ci_builds_with_the_locked_cmake_and_ninja() -> None:
    steps = get_steps(load_action("build-setup"))
    (python,) = [step for step in steps if local_action(step) == "setup-python"]
    assert python["with"]["groups"].split(",")[-1] == "cmake"
    # Qt's installer runs CMake.
    installs = [i for i, step in enumerate(steps) if local_action(step) == "qt-install"]
    assert steps.index(python) < min(installs)
    cmake = uv_lock_version("cmake")
    assert cmake is not None
    assert Version(cmake) >= Version(CONFIG["build"]["cmake_minimum_version"])
    assert uv_lock_version("ninja") is not None


def test_the_locked_nodejs_has_the_major_version_ci_uses() -> None:
    """`just docs` runs the docs group's Node.js, and docs.yml the one docs/.nvmrc names."""
    locked = uv_lock_version("nodejs-wheel")
    assert locked is not None
    assert Version(locked).major == int((REPO_ROOT / "docs/.nvmrc").read_text(encoding="utf-8"))


def _tracked_pins() -> dict[str, str]:
    """Each dependency Renovate's custom managers extract from build-config.json, and its value."""
    config_text = (REPO_ROOT / ".github/build-config.json").read_text(encoding="utf-8")
    tracked = {}
    for manager in RENOVATE["customManagers"]:
        if "/^\\.github/build-config\\.json$/" in manager["managerFilePatterns"]:
            for pattern in manager["matchStrings"]:
                for match in re.finditer(pattern.replace("(?<", "(?P<"), config_text):
                    name = manager.get("depNameTemplate") or match["depName"]
                    tracked[name] = match["currentValue"]
    return tracked


def _rules_naming(name: str) -> list[dict[str, Any]]:
    return [
        rule
        for rule in RENOVATE["packageRules"]
        if name in [*rule.get("matchDepNames", []), *rule.get("matchPackageNames", [])]
    ]


def test_renovate_tracks_every_pin() -> None:
    released_tools = {
        pin["repository"]: pin.get("version") or pin["tag"]
        for pin in CONFIG["tools"].values()
        if pin.keys() & {"version", "tag"}
    }
    appimage_tools = {pin["repository"]: pin["tag"] for pin in CONFIG["appimage"].values()}
    ca_bundle_date = re.fullmatch(r".*/cacert-(.+)\.pem", CONFIG["gstreamer"]["ca_bundle_url"])
    assert ca_bundle_date is not None
    assert _tracked_pins() == {
        "openssl/openssl": CONFIG["android"]["openssl_version"],
        "curl-ca-bundle": ca_bundle_date[1],
        **released_tools,
        **appimage_tools,
    }

    # A release rebuilt in place under one tag has no version to follow.
    rolling = {name for name, tag in appimage_tools.items() if tag == "continuous"}
    disabled = {
        name
        for name in appimage_tools
        if any(rule.get("enabled") is False for rule in _rules_naming(name))
    }
    assert disabled == rolling

    # build-config.json also pins these releases' SHA-256 digests, which Renovate cannot
    # update, so none may join the weekly group PR or open a PR before it is approved.
    rules = RENOVATE["packageRules"]
    weekly = next(i for i, rule in enumerate(rules) if rule.get("groupName") == "all dependencies")
    held = {
        name
        for rule in rules[weekly + 1 :]
        if rule.get("dependencyDashboardApproval") is True and rule.get("groupName", "") is None
        for name in rule.get("matchDepNames", [])
    }
    assert {*released_tools, *appimage_tools, "openssl/openssl", "curl-ca-bundle"} - rolling <= held


def test_workflows_read_only_build_config_keys_that_exist() -> None:
    read = 0
    for label, _, steps in step_groups():
        for step in steps:
            for keys in re.findall(
                r"read_config\.py --(?:github-output|get) ([\w. ]+)", step.get("run", "")
            ):
                for key in keys.split():
                    assert lookup_dotted(CONFIG, key, None) is not None, (label, key)
                    read += 1
    assert read


def test_renovate_version_rules_accept_the_pinned_values() -> None:
    """A pin outside its rule's allowedVersions or versioning scheme would silently stop updating."""
    checked = 0
    for name, value in _tracked_pins().items():
        for rule in _rules_naming(name):
            if (allowed := rule.get("allowedVersions", "")).startswith("/"):
                assert re.search(allowed.strip("/"), value), name
                checked += 1
            if (versioning := rule.get("versioning", "")).startswith("regex:"):
                scheme = versioning.removeprefix("regex:").replace("(?<", "(?P<")
                assert re.fullmatch(scheme, value), name
                checked += 1
    assert checked


def test_renovate_holds_the_qt_coupled_android_toolchain_for_approval() -> None:
    """Qt's Android template pins these; an unreviewed bump can outrun the compileSdk Qt supports."""
    (rule,) = [
        rule
        for rule in RENOVATE["packageRules"]
        if "com.android.tools.build:gradle" in rule.get("matchDepNames", [])
    ]
    assert rule["dependencyDashboardApproval"] is True
    assert rule["groupName"] == "android toolchain"
    assert set(rule["matchManagers"]) == {"gradle", "gradle-wrapper"}
    # The gradle-wrapper manager names the wrapper's Gradle "gradle".
    assert "gradle" in rule["matchDepNames"]
    held = [re.compile(fnmatch.translate(name)) for name in rule["matchDepNames"]]
    build_gradle = (REPO_ROOT / "android/build.gradle").read_text(encoding="utf-8")
    coupled = [
        dependency
        for dependency in re.findall(r"""['"]([\w.-]+:[\w.-]+):[^'"]+['"]""", build_gradle)
        if dependency.startswith(("androidx.", "com.android.", "org.jetbrains.kotlin:"))
    ]
    assert "androidx.core:core" in coupled
    for dependency in coupled:
        assert any(name.match(dependency) for name in held), dependency


@pytest.mark.parametrize(
    ("event", "cache_hit", "saves"),
    [
        ("push", "", True),
        ("schedule", "false", True),
        ("push", "true", False),
        # Copilot sessions cannot write the cache; a save only logs "cache write denied".
        ("dynamic", "", False),
    ],
)
def test_apt_downloads_are_saved_by_runs_that_may_write_the_cache(
    event: str, cache_hit: str, saves: bool
) -> None:
    (save,) = (
        step
        for step in get_steps(load_action("install-dependencies"))
        if uses_action(step, "actions/cache/save")
    )
    context = {
        "runner": {"os": "Linux"},
        "github": {"event_name": event},
        "steps": {"apt-cache": {"outputs": {"cache-hit": cache_hit}}},
    }
    assert bool(evaluate_expression(save["if"], context)) is saves


def test_jobs_installing_dependencies_get_the_pinned_tools_first() -> None:
    """The helper skips the distro CMake, Ninja, ccache and mold; build-setup and its cache install them."""
    checked = 0
    for label, _, steps in step_groups(actions=False):
        # Windows installs MSVC before build-setup.
        if label.startswith("windows.yml:"):
            continue
        used = [local_action(step) for step in steps]
        if "install-dependencies" not in used:
            continue
        assert "build-setup" in used[: used.index("install-dependencies")], label
        checked += 1
    assert checked
